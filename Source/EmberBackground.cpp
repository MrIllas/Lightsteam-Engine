#define NOMINMAX
#include "ModuleAudio.h"
#include "ModuleEditor.h"
#include "Application.h"
#include "ModuleInput.h"
#include "ModuleScene.h"
#include "ModuleUI.h"
#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "ComponentTransform.h"
#include "ComponentAnimator.h"
#include "ComponentCamera.h"
#include "EmberPreview.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "GameTime.h"
#include "PlayerAPI.h"
#include "SceneFormat.h"
#include "WindowAIChat.h"
#include "WindowProjectSettings.h"
#include "ProjectCatalog.h"
#include "Authoring.h"
#include "EmberGuidance.h"
#include "EmberPhysics.h"
#include "EmberVault.h"
#include "EmberPlayChecks.h"
#include "LSUUID.h"
#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <userenv.h>
#include <sddl.h>
#else
#include "Platform/macOS/Child.h"
#include <sandbox.h>
#include <fcntl.h>
#include <sys/resource.h>
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <span>
#include <thread>
#include <vector>

#pragma comment(lib, "userenv.lib")
#pragma comment(lib, "advapi32.lib")

namespace
{
	namespace fs = std::filesystem;
	using Ember::Json;
	using namespace std::chrono_literals;

	void ReportCompilerErrors(const Json& diagnostics, bool saved = false)
	{
		std::string text = saved ? "Script saved. C# compilation failed." : "C# compilation failed.";
		size_t count = 0;
		for (auto& d : diagnostics)
		{
			if (!d.is_object() || d.value("severity", "Error") != "Error") continue;
			auto safe = [&](const char* key, size_t limit)
			{
				auto value = d.value(key, "");
				if (value.size() > limit || Ember::SensitiveText(value) || value.find_first_of("\r\n\0", 0, 3) != value.npos)
				{
					return std::string("[withheld]");
				}
				return value;
			};
			auto code = safe("code", 24), path = safe("path", 240);
			if (path.find(':') != path.npos || path.starts_with('/') || path.starts_with('\\') || path.contains(".."))
			{
				path = path.substr(path.find_last_of(":/\\") + 1);
			}
			// #error can embed arbitrary source text in a diagnostic.
			auto message = code == "CS1029" ? std::string("#error directive") : safe("message", 400);
			if (++count > 8 || text.size() > 2400)
			{
				text += "\nAdditional errors omitted.";
				break;
			}
			text += "\n" + code + " " + path + "(" + std::to_string(d.value("line", 0)) + "," +
				std::to_string(d.value("column", 0)) + ") " + message;
		}
		if (count) throw Ember::CompilerIssue(text + Ember::UnityCorrections(text));
	}

#ifdef _WIN32
	void Check(bool valid, const char* operation)
	{
		if (!valid) throw std::runtime_error(std::string(operation) + " failed (" + std::to_string(GetLastError()) + ").");
	}

	struct Handle
	{
		HANDLE value = nullptr;
		~Handle()
		{
			if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
		}
	};

	// The container can execute only the staged copy of our runtime. The original
	// installation and project never receive extra ACL entries.
	struct Sandbox
	{
		SECURITY_CAPABILITIES caps{};
		std::wstring name;
		fs::path directory;
		Handle job, process;

		~Sandbox()
		{
			if (job.value) TerminateJobObject(job.value, 1);
			if (process.value) WaitForSingleObject(process.value, 3000);
			if (caps.AppContainerSid)
			{
				FreeSid(caps.AppContainerSid);
				DeleteAppContainerProfile(name.c_str());
			}
			std::error_code ec;
			if (!directory.empty()) fs::remove_all(directory, ec);
		}

		void Grant(fs::path path, bool write)
		{
			EXPLICIT_ACCESSW access{};
			access.grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_EXECUTE;
			if (write) access.grfAccessPermissions |= FILE_GENERIC_WRITE | DELETE | FILE_DELETE_CHILD;
			access.grfAccessMode = GRANT_ACCESS;
			access.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
			access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
			access.Trustee.ptstrName = static_cast<LPWSTR>(caps.AppContainerSid);
			PACL acl = nullptr, prior = nullptr;
			PSECURITY_DESCRIPTOR descriptor = nullptr;
			auto status = GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &prior, nullptr, &descriptor);
			if (!status) status = SetEntriesInAclW(1, &access, prior, &acl);
			auto text = path.wstring();
			if (!status) status = SetNamedSecurityInfoW(text.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, acl, nullptr);
			LocalFree(acl);
			LocalFree(descriptor);
			if (status) throw std::runtime_error("Cannot configure the disposable directory.");
			if (!write) return;
			Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"S:(ML;OICI;NW;;;LW)", SDDL_REVISION_1, &descriptor, nullptr) != 0, "Worker integrity label");
			const auto ok = SetFileSecurityW(text.c_str(), LABEL_SECURITY_INFORMATION, descriptor);
			LocalFree(descriptor);
			Check(ok != 0, "Worker directory integrity");
		}

		void Launch(std::stop_token stop, const fs::path& bin)
		{
			auto temp = fs::temp_directory_path() / ("Ember-" + LS_UUID::Generate());
			Check(fs::create_directory(temp), "Worker folder");
			directory = temp;
			name = L"Lightsteam." + directory.filename().wstring();
			auto hr = CreateAppContainerProfile(name.c_str(), L"Ember", L"Disposable script check", nullptr, 0, &caps.AppContainerSid);
			if (FAILED(hr)) throw std::runtime_error("AppContainer unavailable (" + std::to_string(HRESULT_CODE(hr)) + ").");
			Grant(directory, false);
			auto work = directory / "work";
			fs::create_directory(work);
			Grant(work, true);
			auto exe = directory / "Lightsteam Engine.exe";
			fs::copy_file(bin / exe.filename(), exe);
			for (auto& file : fs::directory_iterator(bin))
			{
				if (file.path().extension() == ".dll") fs::copy_file(file.path(), directory / file.path().filename());
			}
			for (auto folder : {"DotNet", "Managed", "ScriptTools"})
			{
				fs::create_directory(directory / folder);
				for (auto& file : fs::recursive_directory_iterator(bin / folder))
				{
					if (stop.stop_requested()) throw std::runtime_error("Cancelled.");
					auto dest = directory / file.path().lexically_relative(bin);
					if (file.is_directory()) fs::create_directories(dest);
					else if (file.is_regular_file()) fs::copy_file(file.path(), dest);
				}
			}
			job.value = CreateJobObjectW(nullptr, nullptr);
			JOBOBJECT_EXTENDED_LIMIT_INFORMATION quota{};
			quota.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_JOB_MEMORY;
			quota.BasicLimitInformation.ActiveProcessLimit = 1;
			quota.JobMemoryLimit = SIZE_T(1536) * 1024 * 1024;
			Check(job.value && SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &quota, sizeof(quota)), "Worker job");
			JOBOBJECT_BASIC_UI_RESTRICTIONS ui{JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_READCLIPBOARD |
				JOB_OBJECT_UILIMIT_WRITECLIPBOARD | JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
				JOB_OBJECT_UILIMIT_GLOBALATOMS | JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_EXITWINDOWS};
			Check(SetInformationJobObject(job.value, JobObjectBasicUIRestrictions, &ui, sizeof(ui)) != 0, "Worker UI restrictions");
			SIZE_T bytes = 0;
			InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
			std::vector<char> storage(bytes);
			STARTUPINFOEXW info{};
			info.StartupInfo.cb = sizeof(info);
			info.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
			info.StartupInfo.wShowWindow = SW_HIDE;
			info.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
			Check(InitializeProcThreadAttributeList(info.lpAttributeList, 1, 0, &bytes) != 0, "Worker attributes");
			auto command = L"\"" + exe.wstring() + L"\" --ember-worker";
			wchar_t windows[MAX_PATH]{};
			GetWindowsDirectoryW(windows, MAX_PATH);
			std::wstring environment;
			for (auto& line : std::vector<std::wstring>{L"APPDATA=" + work.wstring(), L"DOTNET_EnableDiagnostics=0",
					 L"LOCALAPPDATA=" + work.wstring(), L"PATH=" + std::wstring(windows) + L"\\System32", L"SystemRoot=" + std::wstring(windows),
					 L"TEMP=" + work.wstring(), L"TMP=" + work.wstring(), L"USERPROFILE=" + work.wstring(), L"WINDIR=" + std::wstring(windows)})
			{
				environment += line + L'\0';
			}
			PROCESS_INFORMATION pi{};
			auto created = UpdateProcThreadAttribute(info.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &caps, sizeof(caps), nullptr, nullptr) &&
				CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | BELOW_NORMAL_PRIORITY_CLASS,
					environment.data(), work.c_str(), &info.StartupInfo, &pi);
			auto error = GetLastError();
			DeleteProcThreadAttributeList(info.lpAttributeList);
			if (!created) throw std::runtime_error("Isolated worker startup failed (" + std::to_string(error) + ").");
			Handle thread{pi.hThread};
			process.value = pi.hProcess;
			if (!AssignProcessToJobObject(job.value, pi.hProcess))
			{
				TerminateProcess(pi.hProcess, 1);
				throw std::runtime_error("Cannot contain the worker process.");
			}
			Check(ResumeThread(thread.value) != DWORD(-1), "Worker start");
		}
	};

	Json Response(const fs::path& path)
	{
		// The response name can be visible while Windows still holds the rename handle.
		Handle handle;
		for (int attempt = 0; ; ++attempt)
		{
			handle.value = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
				FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
			if (handle.value != INVALID_HANDLE_VALUE) break;
			const DWORD error = GetLastError();
			if (attempt >= 10 || (error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION))
			{
				throw std::runtime_error("Cannot open worker response (" + std::to_string(error) + ").");
			}
			std::this_thread::sleep_for(15ms);
		}
		BY_HANDLE_FILE_INFORMATION info{};
		Check(GetFileInformationByHandle(handle.value, &info), "Inspecting worker response");
		if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT ||
			info.nFileSizeHigh || info.nFileSizeLow > 4 * 1024 * 1024) throw std::runtime_error("Invalid worker response.");
		std::string data(info.nFileSizeLow, '\0');
		DWORD bytes = 0;
		Check(ReadFile(handle.value, data.data(), info.nFileSizeLow, &bytes, nullptr) && bytes == data.size(), "Worker response");
		if (Ember::SensitiveText(data)) throw std::runtime_error("Worker results may contain credentials.");
		return Json::parse(data);
	}

#else
	struct Sandbox
	{
		fs::path directory;
		Mac::Child process;
		~Sandbox()
		{
			process.Stop();
			std::error_code ignored;
			if (!directory.empty()) fs::remove_all(directory, ignored);
		}
		void Launch(std::stop_token stop, const fs::path& bin)
		{
			if (stop.stop_requested()) throw std::runtime_error("Worker cancelled.");
			auto temp = fs::temp_directory_path() / ("Ember-" + LS_UUID::Generate());
			if (mkdir(temp.c_str(), 0700)) throw std::system_error(errno, std::generic_category());
			directory = temp;
			auto work = temp / "work";
			fs::create_directory(work);
			auto exe = (bin / "LightsteamEngine").string();
			char mode[] = "--ember-worker";
			auto home = "HOME=" + work.string(), tmp = "TMPDIR=" + work.string();
			char diagnostics[] = "DOTNET_EnableDiagnostics=0";
			char* args[] = {exe.data(), mode, nullptr};
			char* env[] = {home.data(), tmp.data(), diagnostics, nullptr};
			process.Start(work, args, env);
		}
	};

	bool RestrictWorker()
	{
		auto work = fs::canonical(fs::current_path());
		auto base = work.parent_path();
		if (work.filename() != "work" || !base.filename().string().starts_with("Ember-") ||
			!base.string().starts_with("/private/var/folders/"))
			return false;
		auto literal = [](const fs::path& path) {
			auto name = path.string();
			if (name.find_first_of("\"\\\r\n") != name.npos) throw std::runtime_error("Invalid sandbox path.");
			return "\"" + name + "\"";
		};
		auto bin = fs::canonical(GameFiles::Binaries());
		std::string profile = R"((version 1)(deny default)
			(allow sysctl-read file-read-metadata)
			(allow mach-lookup (global-name "com.apple.system.logger"))
			(allow file-read* (subpath "/System") (subpath "/usr/lib") (subpath "/usr/share")
				(subpath "/private/var/db/timezone") (literal "/dev/urandom") (literal "/dev/random"))
			(allow file-read* file-write* (literal "/dev/null"))
		)";
		profile += "(allow file-read* (subpath " + literal(base) + "))";
		for (auto folder : {"DotNet", "Managed", "ScriptTools"})
			profile += "(allow file-read* (subpath " + literal(bin / folder) + "))";
		profile += "(allow file-write* (subpath " + literal(work) + "))";
		char* error = nullptr;
		auto result = sandbox_init(profile.c_str(), 0, &error);
		if (error) sandbox_free_error(error);
		return result == 0;
	}

	Json Response(const fs::path& path)
	{
		int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
		if (fd < 0) throw std::system_error(errno, std::generic_category());
		struct Close { int fd; ~Close() { close(fd); } } closeFile{fd};
		struct stat info{};
		if (fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_nlink != 1 || info.st_size > 4 * 1024 * 1024)
			throw std::runtime_error("Invalid worker response.");
		std::string data(info.st_size, '\0');
		if (read(fd, data.data(), data.size()) != info.st_size) throw std::runtime_error("Worker response incomplete.");
		if (Ember::SensitiveText(data)) throw std::runtime_error("Worker results may contain credentials.");
		return Json::parse(data);
	}

#endif
	Json CameraAssets(const std::string& scene)
	{
		Json result = Json::object();
		for (auto& [id, resource] : ResourceProperties::Instance()->resources)
		{
			auto* asset = dynamic_cast<CameraAsset*>(resource);
			if (!asset || asset->GetProjectFile().empty() || !scene.contains(id)) continue;
			auto* files = FileSystemProperties::Instance();
			if (files->IsProjectPath(asset->GetAssetsFile()) && !files->CanAIRead(asset->GetAssetsFile())) continue;
			// Only the dimensions affect simulation. Keep sky textures in the editor process.
			Json settings = Json::object();
			if (asset->GetType() == RESOURCE_TYPE::RENDER_TEXTURE)
			{
				settings["width"] = asset->Settings().at("width");
				settings["height"] = asset->Settings().at("height");
			}
			result[id] = {{"type", asset->GetType()}, {"settings", settings}};
		}
		return result;
	}

	Json AudioAssets(const std::string& scene)
	{
		Json result = Json::object();
		auto* files = FileSystemProperties::Instance();
		auto& resources = ResourceProperties::Instance()->resources;
		auto referenced = scene;
		for (auto& [id, resource] : resources)
		{
			if (!resource || resource->GetType() != RESOURCE_TYPE::AUDIO_PLAYLIST || !scene.contains(id)) continue;
			auto path = resource->GetAssetsFile();
			if (path.empty() || !files->CanAIRead(path)) continue;
			auto list = Audio::Json::parse(GameFiles::Read(Projects::FromUtf8(path)));
			Audio::ValidatePlaylist(list);
			referenced += list.dump();
			result[id] = list;
		}
		for (auto& [id, resource] : resources)
		{
			auto* clip = dynamic_cast<ResourceAudioClip*>(resource);
			if (!clip || !referenced.contains(id) || !files->CanAIRead(clip->GetAssetsFile())) continue;
			auto info = Audio::ClipSettings();
			for (auto key : {"seconds", "channels", "loopStart", "loopEnd"})
				if (clip->settings.contains(key)) info[key] = clip->settings.at(key);
			result[id] = info;
		}
		return result;
	}

	Json SimulationSettings(const GameConfig& game)
	{
		return {{"width", game.width}, {"height", game.height}, {"layers", game.layers},
			{"audio", game.audio}, {"gravity", game.gravity}, {"ignoredCollisions", game.ignoredCollisions}};
	}

	Scripts::Json SimulationView(bool feedsOnly)
	{
		using Data = Scripts::Json;
		auto* cameras = CameraProperties::Instance();
		Data render = {{"time", WorldTime::Get().elapsed}, {"frame", GameTime::GetFrameCount()},
			{"cameras", Data::array()}, {"poses", Data::object()}};
		auto visit = [&](auto& self, GameObject* node) -> void
		{
			if (!node->active) return;
			auto* t = node->GetComponent<ComponentTransform>(TRANSFORM);
			if (auto* camera = node->GetComponent<ComponentCamera>(CAMERA); t && camera && camera->active &&
				(!feedsOnly || camera->camera.options.mode == CameraOptions::Mode::Texture))
			{
				camera->SyncTransform();
				auto& f = camera->camera.frustum;
				auto vector = [](float3 v) { return Data::array({v.x, v.y, v.z}); };
				Data lens = {{"pos", vector(f.pos)}, {"front", vector(f.front)}, {"up", vector(f.up)},
					{"node", node->uuid}, {"settings", camera->camera.Settings()}, {"main", camera == cameras->Main()}, {"requested", camera->camera.requested}};
				if (camera == cameras->Main()) render["camera"] = lens;
				render["cameras"].push_back(lens);
				if (feedsOnly) camera->camera.requested = false;
			}
			if (auto* animator = node->GetComponent<ComponentAnimator>(ANIMATOR); animator && animator->active && animator->rig)
			{
				auto& rig = render["poses"]["rig:" + node->uuid];
				rig["morphs"] = animator->morphs;
				for (auto& m : animator->matrices)
					rig["bones"].push_back(std::vector<float>(m.ptr(), m.ptr() + 16));
			}
			auto* mesh = node->GetComponent(MESH_RENDERER);
			auto* light = node->GetComponent(LIGHT);
			if (t && ((mesh && mesh->active) || (light && light->active)))
			{
				auto matrix = t->GetWorldMatrix();
				auto& values = render["poses"][node->uuid];
				for (auto& row : matrix.v)
				{
					for (float value : row)
					{
						values.push_back(value);
					}
				}
			}
			for (auto* child : node->children)
			{
				self(self, child);
			}
		};
		visit(visit, SceneProperties::Instance()->root);
		return render;
	}

	void FillStates(std::span<uint8_t> states, const Scripts::Json& input, const char* key)
	{
		if (!input.contains(key)) return;
		for (auto& [code, state] : input.at(key).items())
		{
			auto index = std::strtoul(code.c_str(), nullptr, 10);
			if (index < states.size()) states[index] = state.get<uint8_t>();
		}
	}

	// Scripts update the UI themselves. A scene without them needs its input here.
	void UpdateInterface(Application& app, const Scripts::Json& input)
	{
		int width, height;
		PlayerAPI::ScreenSize(app, width, height);
		app.ui->Frame(SceneProperties::Instance()->root, width, height, CameraProperties::Instance()->gameView);
		uint8_t keys[SDL_SCANCODE_COUNT] = {}, buttons[MAX_MOUSE_BUTTONS + 1] = {};
		FillStates(keys, input, "key");
		FillStates(buttons, input, "mouse");
		float wheel = input.value("wheel", 0.f);
		auto point = input.value("pointer", std::vector<float>{-1, -1});
		app.ui->Input(keys, buttons, wheel, point.at(0), point.at(1));
		app.ui->FinishEvents();
	}

	// A single Play or Tick can advance many frames before the editor asks for an image.
	// Send only camera and pose changes, leaving texture pixels in the editor process.
	void RecordFeeds(Scripts::Json& previous, Scripts::Json& updates)
	{
		auto& cameras = CameraProperties::Instance()->gameCameras;
		if (std::ranges::none_of(cameras, [](ComponentCamera* camera)
			{ return camera->camera.options.mode == CameraOptions::Mode::Texture && camera->ActiveInScene(); })) return;

		auto state = SimulationView(true);
		Scripts::Json change = {{"time", state.at("time")}, {"frame", state.at("frame")}};
		if (!previous.contains("cameras") || previous.at("cameras") != state.at("cameras"))
			change["cameras"] = state.at("cameras");
		auto& poses = state.at("poses");
		auto& old = previous["poses"];
		for (const auto& [id, pose] : poses.items())
		{
			if (!old.contains(id) || old.at(id) != pose) change["poses"][id] = pose;
		}
		for (const auto& [id, pose] : old.items())
		{
			if (!poses.contains(id)) change["poses"][id] = nullptr;
		}
		updates.push_back(std::move(change));
		previous = std::move(state);
	}

	struct Worker
	{
		uint64_t revision = 0;
		std::string scene;
		Json settings;
		std::string meshes;
		Json cameraAssets, audioAssets;
		bool play = false;
		std::atomic_bool finished = false;
		std::mutex mutex;
		Json request, reply;
		std::unique_ptr<Ember::SimulationPreview> preview;
		struct Stage
		{
			fs::path file;
			~Stage()
			{
				std::error_code ec;
				if (!file.empty()) fs::remove(file, ec);
			}
		} staged;
		std::jthread thread;

		void CopyAsset(fs::path source)
		{
			staged.file = fs::absolute(".lightsteam") / ("import-" + LS_UUID::Generate() + ".tmp");
			thread = std::jthread([this, source = std::move(source)](std::stop_token stop)
			{
#ifdef _WIN32
				auto cancelled = [](LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE, LPVOID token) -> DWORD
				{
					return static_cast<std::stop_token*>(token)->stop_requested() ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
				};
				auto copied = CopyFileExW(source.c_str(), staged.file.c_str(), cancelled, &stop, nullptr, COPY_FILE_FAIL_IF_EXISTS);
#else
				std::error_code error;
				bool copied = !stop.stop_requested() && fs::copy_file(source, staged.file, error) && !stop.stop_requested();
#endif
				std::lock_guard lock(mutex);
				reply = copied ? Json{{"ok", true}} : Json{{"error", "Could not stage asset."}};
				finished = true;
			});
		}

		void Build(GameBuilder::Settings settings, std::unique_ptr<Authoring::Project> scripts)
		{
			thread = std::jthread([this, settings = std::move(settings), scripts = std::move(scripts)](std::stop_token stop)
			{
				Json result;
				try
				{
					const auto path = GameBuilder::Package(settings, *scripts, stop);
					result = {{"ok", true}, {"executable", Projects::Utf8(path)}};
				}
				catch (const std::exception& e)
				{
					result = {{"error", e.what()}};
				}
				std::lock_guard lock(mutex);
				reply = std::move(result);
				finished = true;
			});
		}

		void Start()
		{
			thread = std::jthread([this, bin = GameFiles::Binaries()](std::stop_token stop)
			{
				try
				{
					Sandbox sandbox;
					sandbox.Launch(stop, bin);
					for (int seq = 0; !stop.stop_requested();)
					{
						Json next;
						{
							std::lock_guard lock(mutex);
							next = std::exchange(request, Json{});
						}
						if (next.is_null())
						{
							std::this_thread::sleep_for(15ms);
							continue;
						}
						const auto suffix = std::to_string(++seq);
						GameFiles::Replace(sandbox.directory / ("command" + suffix), next.dump());
						const auto file = sandbox.directory / "work" / ("response" + suffix);
						auto deadline = std::chrono::steady_clock::now() + 60s;
						while (!fs::exists(file))
						{
							if (stop.stop_requested()) break;
							if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("Worker timed out.");
#ifdef _WIN32
							if (WaitForSingleObject(sandbox.process.value, 15) == WAIT_OBJECT_0 && !fs::exists(file))
							{
								DWORD code = 0;
								GetExitCodeProcess(sandbox.process.value, &code);
#else
							if (sandbox.process.Wait(15ms) && !fs::exists(file))
							{
								int code = sandbox.process.ExitCode();
#endif
								throw std::runtime_error("Worker exited (" + std::to_string(code) + ").");
							}
						}
						if (stop.stop_requested()) break;
						auto result = Response(file);
						std::lock_guard lock(mutex);
						reply = std::move(result);
						if (!play || reply.contains("error") || !reply.value("ok", false)) break;
					}
				}
				catch (const std::exception& e)
				{
					std::lock_guard lock(mutex);
					reply = {{"error", std::string("Isolated check stopped. ") + e.what()}};
				}
				finished = true;
			});
		}
	};

	struct Workers
	{
		std::map<int, std::unique_ptr<Worker>> active;
		std::vector<std::unique_ptr<Worker>> retiring;

		void Cancel(int id)
		{
			for (auto it = active.begin(); it != active.end();)
			{
				if (id && it->first != id)
				{
					++it;
					continue;
				}
				it->second->preview.reset();
				it->second->thread.request_stop();
				retiring.push_back(std::move(it->second));
				it = active.erase(it);
			}
			std::erase_if(retiring, [](auto& worker) { return worker->finished.load(); });
		}
	};
}

void ModuleEditor::ConnectBackground(Ember::Executor& api)
{
	auto workers = std::make_shared<Workers>();
	api.simulation = [this, workers](int id) -> Ember::SimulationPreview*
	{
		if (!workers->active.contains(id)) return {};
		auto& worker = *workers->active.at(id);
		if (!worker.play) return {};
		if (worker.revision != Authoring::GetProject().Version() || worker.scene != Scripts::Snapshot(app->scene->Authored()).dump() ||
			worker.settings != SimulationSettings(projectSettings->settings.game) || worker.cameraAssets != CameraAssets(worker.scene))
		{
			throw std::runtime_error("Simulation is stale. Repeat Play before capturing.");
		}
		return worker.preview.get();
	};
	api.cancelWork = [this, workers](int id)
	{
		workers->Cancel(id);
		if (!id) perspectives.clear();
		else perspectives.erase(id);
	};
	api.background = [this, workers, execute = api.execute](int id, Ember::Step& step, Json& output)
	{
		auto& op = step.action;
		auto& project = Authoring::GetProject();
		auto& scene = *app->scene;
		auto& active = workers->active;
		const bool saving = op == "save_code" && step.args.value("path", "").ends_with(".cs");
		const bool compile = op == "compile" && (!step.args.contains("path") || step.args.value("path", "").ends_with(".cs"));
		const bool start = op == "play";
		const bool build = op == "build";
		const bool containedPublish = op == "publish_scripts" && project.Contained();
		if (op == "publish_scripts" && !containedPublish)
		{
			if (!step.started)
			{
				if (project.Busy()) return false;
				const auto started = project.Compile();
				if (!started.ok) throw std::runtime_error(started.Message());
				step.waitingFor = "Publishing approved scripts";
				step.started = true;
			}
			if (project.Busy()) return false;
			const auto status = project.Status();
			if (!status.value("current", false) || project.awaitingPublication)
			{
				if (step.inputRevision == project.Version()) ReportCompilerErrors(status.at("diagnostics"));
				throw std::runtime_error("Live publication failed or the source changed. Read diagnostics.");
			}
			output = "Published";
			return true;
		}
		if (op == "import_asset")
		{
			if (!step.started)
			{
				workers->Cancel(id);
				auto job = std::make_unique<Worker>();
				fs::create_directories(".lightsteam");
				job->CopyAsset(Projects::FromUtf8(step.args.at("source").get<std::string>()));
				active[id] = std::move(job);
				step.waitingFor = "Copying asset";
				step.started = true;
				return false;
			}
			auto& job = *active.at(id);
			if (!job.finished) return false;
			if (!job.reply.value("ok", false)) throw std::runtime_error("Could not stage asset.");
			step.importStage = Projects::Utf8(job.staged.file);
			output = execute(step);
			workers->Cancel(id);
			return true;
		}
		if (build && !step.started)
		{
			if (step.args.value("run", false)) throw std::runtime_error("Use build without run and test with isolated Play.");
			if (!projectSettings->loaded || projectSettings->dirty || projectSettings->pendingInput)
			{
				throw std::runtime_error("Finish the pending Project Settings edit first.");
			}
			auto scripts = project.ExportSnapshot();
			workers->Cancel(id);
			auto job = std::make_unique<Worker>();
			job->revision = project.Version();
			job->Build(projectSettings->settings, std::move(scripts));
			active[id] = std::move(job);
			step.waitingFor = "Packaging saved game content";
			step.started = true;
			return false;
		}
		if (op == "stop")
		{
			workers->Cancel(id);
			output = "Background Play stopped.";
			return true;
		}
		if (op == "game_state" && !active.contains(id))
		{
			output = {{"playing", false}, {"isolated", true}};
			return true;
		}
		if (saving && !step.started)
		{
			output = execute(step);
			if (!ai->AutomaticCompilation() || ai->GetApprovals().GetPolicy("compile") != Ember::Policy::Automatic)
			{
				return true;
			}
		}
		else if (!build && !saving && !compile && !start && !containedPublish && op != "pause" && op != "resume" && op != "tick" && op != "game_state") return true;
		if (!step.started)
		{
			Json command = {{"action", saving ? "compile" : op}, {"args", step.args}};
			if (start || compile || saving || containedPublish)
			{
				workers->Cancel(id);
				auto worker = std::make_unique<Worker>();
				worker->play = start;
				worker->revision = project.Version();
				command["files"] = project.Documents();
				if (start)
				{
					auto data = Scripts::Snapshot(scene.Authored());
					worker->scene = data.dump();
					worker->settings = SimulationSettings(projectSettings->settings.game);
					command["viewport"] = worker->settings;
					command["meshes"] = EmberPhysics::DescribeMeshes(scene.Authored());
					worker->meshes = command.at("meshes").dump();
					worker->cameraAssets = CameraAssets(worker->scene);
					worker->audioAssets = AudioAssets(worker->scene);
					worker->preview = std::make_unique<Ember::SimulationPreview>();
					for (const auto& [assetId, entry] : worker->cameraAssets.items())
					{
						if (entry.at("type") == RESOURCE_TYPE::RENDER_TEXTURE)
						{
							auto* asset = CameraAsset::Find(assetId, RESOURCE_TYPE::RENDER_TEXTURE);
							worker->preview->Seed(*asset);
						}
					}
					command["cameraAssets"] = worker->cameraAssets;
					command["audioAssets"] = worker->audioAssets;
					command["scene"] = data;
					command["path"] = scene.Path(true);
				}
				worker->request = std::move(command);
				worker->Start();
				active[id] = std::move(worker);
			}
			else
			{
				if (!active.contains(id) || !active.at(id)->play) throw std::runtime_error("Start isolated Play first.");
				auto& worker = *active.at(id);
				std::lock_guard lock(worker.mutex);
				worker.request = std::move(command);
			}
			step.started = true;
			step.waitingFor = "Running an isolated check";
			return false;
		}
		if (!active.contains(id)) throw std::runtime_error("Isolated check was cancelled.");
		auto& worker = *active.at(id);
		{
			std::lock_guard lock(worker.mutex);
			if (worker.reply.is_null()) return false;
			output = std::exchange(worker.reply, Json{});
		}
		step.waitingFor.clear();
		const auto revision = worker.revision;
		bool stale = revision != project.Version();
		if (worker.play && !stale)
		{
			stale = worker.settings != SimulationSettings(projectSettings->settings.game) ||
				worker.scene != Scripts::Snapshot(scene.Authored()).dump() || worker.cameraAssets != CameraAssets(worker.scene) ||
				worker.audioAssets != AudioAssets(worker.scene);
			if (!stale && step.ChecksGameplay())
			{
				stale = worker.meshes != EmberPhysics::DescribeMeshes(scene.Authored()).dump();
			}
		}
		if (worker.play && output.contains("render"))
		{
			worker.preview->Receive(std::move(output["render"]));
			output.erase("render");
		}
		if (!worker.play || stale || !output.value("ok", false)) workers->Cancel(id);
		if (stale) throw std::runtime_error("Inputs changed during testing. Ignore the result, inspect the latest changes and repeat the affected check.");
		if (output.contains("error")) throw std::runtime_error((saving ? std::string("Saved. ") : std::string{}) + output.at("error").get<std::string>());
		if (!output.value("ok", false))
		{
			if (output.contains("diagnostics"))
			{
				if (project.Contained())
				{
					project.Publish(revision, {{"ok", false}, {"diagnostics", output.at("diagnostics")}});
				}
				ReportCompilerErrors(output.at("diagnostics"), saving);
			}
			throw Ember::EditorIssue("Isolated check failed without compiler diagnostics.");
		}
		if (saving) output["saved"] = true;
		if (containedPublish)
		{
			const auto published = project.Publish(revision, output);
			if (!published.ok) throw std::runtime_error(published.Message());
			output = "Published";
		}
		return true;
	};
}

int EmberWorkerMain()
{
#ifdef _WIN32
	Handle token;
	DWORD isolated = 0, bytes = 0;
	BOOL job = FALSE;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value) ||
		!GetTokenInformation(token.value, TokenIsAppContainer, &isolated, sizeof(isolated), &bytes) || !isolated ||
		!IsProcessInJob(GetCurrentProcess(), nullptr, &job) || !job) return 2;
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#else
	if (!RestrictWorker()) return 2;
#endif
	using Data = Scripts::Json;
	std::unique_ptr<Application> app;
	Data input = Data::object();
	Data previousFeeds;
	Scripts::syntheticInput = &input;
	for (int seq = 1;; ++seq)
	{
		auto suffix = std::to_string(seq);
		auto file = fs::path("..") / ("command" + suffix);
		while (!fs::exists(file))
		{
			std::this_thread::sleep_for(15ms);
		}
		Data reply;
		try
		{
			auto request = Data::parse(GameFiles::Read(file));
			auto action = request.at("action").get<std::string>();
			if (seq == 1)
			{
				auto& files = request.at("files");
				if (!files.empty())
				{
					reply = Scripts::Invoke({{"tool", "compile"}, {"files", files}, {"output", "out"}});
					if (action != "publish_scripts") reply.erase("classes");
				}
				else reply = {{"ok", true}, {"diagnostics", Data::array()}, {"classes", Data::object()}};
				if (action == "play" && reply.at("ok").get<bool>())
				{
					PlayerAPI::Configure(request.at("viewport").get<GameConfig>());
					app = std::make_unique<Application>(nullptr);
					app->camera->Init();
					app->scene->Init();
					app->audio->Begin(PlayerAPI::GetSettings(), true);
					EmberPhysics::LoadMeshes(request.at("meshes"));
					for (auto& [id, entry] : request.at("cameraAssets").items())
					{
						auto type = entry.at("type").get<RESOURCE_TYPE>();
						ResourceProperties::Instance()->resources[id] = new CameraAsset(id, type, entry.at("settings"));
					}
					for (auto& [id, entry] : request.at("audioAssets").items())
					{
						auto& resources = ResourceProperties::Instance()->resources;
						if (entry.contains("tracks")) resources[id] = new ResourceAudioPlaylist(id, entry);
						else
						{
							auto* clip = new ResourceAudioClip(id);
							clip->settings = entry;
							resources[id] = clip;
						}
					}
					auto& objects = request.at("scene");
					auto root = SceneFormat::Instantiate(objects, false);
					auto* scene = SceneProperties::Instance();
					delete scene->root;
					scene->root = root.release();
					GameTime::Play();
					Scripts::Start(*app, files.empty() ? "" : "out/GameScripts.dll");
					Scripts::Bind();
				}
			}
			if (app)
			{
				Data updates = Data::array();
				auto& args = request.at("args");
				std::optional<Ember::PlayChecks> checks;
				if (args.contains("checks")) checks.emplace(SceneProperties::Instance()->root, args.at("checks"));
				if (action == "pause") GameTime::Pause();
				if (action == "resume") GameTime::Unpause();
				if (action == "play" || action == "tick" || action == "resume")
				{
					input = args.value("input", Data::object());
					auto frames = std::clamp(args.value("frames", 1), 1, 600);
					for (int i = 0; i < frames; ++i)
					{
						if (!Scripts::Running()) UpdateInterface(*app, input);
						app->scene->Step(WorldTime::fixedDeltaTime, action == "tick");
						RecordFeeds(previousFeeds, updates);
						for (auto key : {"key", "mouse"})
						{
							if (input.contains(key))
							{
								for (auto& state : input[key])
								{
									if (state == KEY_DOWN) state = KEY_REPEAT;
									else if (state == KEY_UP) state = KEY_IDLE;
								}
							}
						}
						input.erase("text");
						input.erase("pad");
						input.erase("motion");
						input.erase("wheel");
					}
					input = Data::object();
				}
				reply = {{"ok", true}, {"isolated", true}, {"mode", "Headless script and physics simulation. Private Game previews use simulated transforms and skeletal poses, authored materials and recorded Game drawings. Interactive handles are omitted. No runtime scene loading."},
					{"playing", true}, {"paused", GameTime::IsPaused()}, {"frame", GameTime::GetFrameCount()},
					{"time", WorldTime::Get().elapsed}, {"gameTime", GameTime::GetElapsed()},
					{"worldTime", WorldTime::Get().elapsed}, {"worldScale", WorldTime::Get().scale},
					{"worldPaused", WorldTime::Get().scale == 0}, {"droppedTime", WorldTime::Get().droppedTime},
					{"messages", Scripts::messages}, {"scriptErrors", Scripts::ErrorCount()},
					{"nodes", Scripts::Snapshot(SceneProperties::Instance()->root)}};
				auto& audio = reply["audio"] = app->audio->Stats();
				auto mixer = app->audio->Mixer();
				for (auto& group : mixer.at("groups"))
					audio["groups"][group.at("id").get<std::string>()] = group.at("volume");
				if (checks) reply["verification"] = checks->Evaluate(SceneProperties::Instance()->root, audio);
				auto& render = reply["render"] = SimulationView(false);
				render["updates"] = std::move(updates);
				auto rows = reply.at("nodes");
				bool hasUI = false;
				for (auto& row : rows)
				{
					auto& components = row.at("Components");
					for (auto it = components.begin(); it != components.end();)
					{
						int type = it->at("Type");
						if (type == UI_CANVAS)
							hasUI = true;
						if (type != TRANSFORM && !UI::IsType(type))
							it = components.erase(it);
						else
							++it;
					}
				}
				if (hasUI)
					render["ui"] = std::move(rows);
				const auto& drawings = Scripts::CaptureGameDrawings();
				if (!drawings.empty())
				{
					auto bytes = Data::to_cbor(drawings);
					if (bytes.size() > 1024 * 1024) throw std::runtime_error("Game drawings exceed the preview limit.");
					render["drawings"] = Ember::Base64(std::string(bytes.begin(), bytes.end()));
					int width, height;
					PlayerAPI::ScreenSize(*app, width, height);
					render["size"] = {width, height};
				}
			}
		}
		catch (const std::exception& e)
		{
			reply = {{"error", e.what()}};
		}
		GameFiles::Replace("response" + suffix, reply.dump(-1, ' ', false, Data::error_handler_t::replace));
		if (!app || reply.contains("error")) return 0;
	}
}
