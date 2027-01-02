#define NOMINMAX
#include "BackgroundJobManager.h"
#include "ModuleAudio.h"
#include "ModuleEditor.h"
#include "Application.h"
#include "ModuleInput.h"
#include "ModuleScene.h"
#include "ModuleUI.h"
#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "ModuleRenderer3D.h"
#include "CameraAsset.h"
#include "EmberMedia.h"
#include "imgui.h"
#include "ComponentCamera.h"
#include "EmberPreview.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "GameTime.h"
#include "PlayerAPI.h"
#include "WindowGame.h"
#include "WindowAIChat.h"
#include "WindowEmberGameplay.h"
#include "WindowProjectSettings.h"
#include "ProjectCatalog.h"
#include "Authoring.h"
#include "EmberGuidance.h"
#include "GameBuilder.h"
#include "ScriptRuntime.h"
#include "EmberVault.h"
#include "EmberPlayChecks.h"
#include "LSUUID.h"
#include <windows.h>
#include <aclapi.h>
#include <userenv.h>
#include <sddl.h>
#include <algorithm>
#include <chrono>
#include <span>
#include <stop_token>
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
		for (const nlohmann::json& d : diagnostics)
		{
			if (!d.is_object() || d.value("severity", "Error") != "Error")
				continue;
			auto safe = [&](const char* key, size_t limit)
			{
				std::string value = d.value(key, "");
				if (value.size() > limit || Ember::SensitiveText(value) || value.find_first_of("\r\n\0", 0, 3) != value.npos)
				{
					return std::string("[withheld]");
				}
				return value;
			};
			std::string code = safe("code", 24), path = safe("path", 240);
			if (path.find(':') != path.npos || path.starts_with('/') || path.starts_with('\\') || path.contains(".."))
			{
				path = path.substr(path.find_last_of(":/\\") + 1);
			}
			// #error can embed arbitrary source text in a diagnostic.
			std::string message = code == "CS1029" ? std::string("#error directive") : safe("message", 400);
			if (++count > 8 || text.size() > 2400)
			{
				text += "\nAdditional errors omitted.";
				break;
			}
			text += "\n" + code + " " + path + "(" + std::to_string(d.value("line", 0)) + "," + std::to_string(d.value("column", 0)) + ") " +
				message;
		}
		if (count)
			throw Ember::CompilerIssue(text + Ember::UnityCorrections(text));
	}

	void Check(bool valid, const char* operation)
	{
		if (!valid)
			throw std::runtime_error(std::string(operation) + " failed (" + std::to_string(GetLastError()) + ").");
	}

	struct Handle
	{
		HANDLE value = nullptr;
		~Handle()
		{
			if (value && value != INVALID_HANDLE_VALUE)
				CloseHandle(value);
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
			if (job.value)
				TerminateJobObject(job.value, 1);
			if (process.value)
				WaitForSingleObject(process.value, 3000);
			if (caps.AppContainerSid)
			{
				FreeSid(caps.AppContainerSid);
				DeleteAppContainerProfile(name.c_str());
			}
			std::error_code ec;
			if (!directory.empty())
				fs::remove_all(directory, ec);
		}

		void Grant(fs::path path, bool write)
		{
			EXPLICIT_ACCESSW access{};
			access.grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_EXECUTE;
			if (write)
				access.grfAccessPermissions |= FILE_GENERIC_WRITE | DELETE | FILE_DELETE_CHILD;
			access.grfAccessMode = GRANT_ACCESS;
			access.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
			access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
			access.Trustee.ptstrName = static_cast<LPWSTR>(caps.AppContainerSid);
			PACL acl = nullptr, prior = nullptr;
			PSECURITY_DESCRIPTOR descriptor = nullptr;
			DWORD status =
				GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &prior, nullptr, &descriptor);
			if (!status)
				status = SetEntriesInAclW(1, &access, prior, &acl);
			std::wstring text = path.wstring();
			if (!status)
				status = SetNamedSecurityInfoW(text.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, acl, nullptr);
			LocalFree(acl);
			LocalFree(descriptor);
			if (status)
				throw std::runtime_error("Cannot configure the disposable directory.");
			if (!write)
				return;
			Check(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"S:(ML;OICI;NW;;;LW)", SDDL_REVISION_1, &descriptor, nullptr) != 0,
				"Worker integrity label");
			const BOOL ok = SetFileSecurityW(text.c_str(), LABEL_SECURITY_INFORMATION, descriptor);
			LocalFree(descriptor);
			Check(ok != 0, "Worker directory integrity");
		}

		void Prepare()
		{
			std::filesystem::path temp = fs::temp_directory_path() / ("Ember-" + LS_UUID::Generate());
			Check(fs::create_directory(temp), "Worker folder");
			directory = temp;
			name = L"Lightsteam." + directory.filename().wstring();
			HRESULT hr = CreateAppContainerProfile(name.c_str(), L"Ember", L"Disposable script check", nullptr, 0, &caps.AppContainerSid);
			if (FAILED(hr))
				throw std::runtime_error("AppContainer unavailable (" + std::to_string(HRESULT_CODE(hr)) + ").");
			Grant(directory, false);
			std::filesystem::path work = directory / "work";
			fs::create_directory(work);
			Grant(work, true);
		}

		void Launch(std::stop_token stop, const fs::path& bin)
		{
			if (stop.stop_requested())
				throw BackgroundJobCancelled();
			std::filesystem::path work = directory / "work";
			std::filesystem::path exe = directory / "Lightsteam Engine.exe";
			wchar_t module[32768]{};
			const DWORD length = GetModuleFileNameW(nullptr, module, DWORD(std::size(module)));
			Check(length && length < std::size(module), "Worker executable path");
			fs::copy_file(module, exe);
			for (const std::filesystem::directory_entry& file : fs::directory_iterator(bin))
			{
				if (stop.stop_requested())
					throw BackgroundJobCancelled();
				if (file.path().extension() == ".dll")
					fs::copy_file(file.path(), directory / file.path().filename());
			}
			for (const char* folder : {"DotNet", "Managed", "ScriptTools"})
			{
				fs::create_directory(directory / folder);
				for (const std::filesystem::directory_entry& file : fs::recursive_directory_iterator(bin / folder))
				{
					if (stop.stop_requested())
						throw BackgroundJobCancelled();
					std::filesystem::path dest = directory / file.path().lexically_relative(bin);
					if (file.is_directory())
						fs::create_directories(dest);
					else if (file.is_regular_file())
						fs::copy_file(file.path(), dest);
				}
			}
			if (stop.stop_requested())
				throw BackgroundJobCancelled();
			job.value = CreateJobObjectW(nullptr, nullptr);
			JOBOBJECT_EXTENDED_LIMIT_INFORMATION quota{};
			quota.BasicLimitInformation.LimitFlags =
				JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_JOB_MEMORY;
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
			std::wstring command = L"\"" + exe.wstring() + L"\" --ember-worker";
			wchar_t windows[MAX_PATH]{};
			GetWindowsDirectoryW(windows, MAX_PATH);
			std::wstring environment;
			for (std::wstring& line :
				std::vector<std::wstring>{L"APPDATA=" + work.wstring(), L"DOTNET_EnableDiagnostics=0", L"LOCALAPPDATA=" + work.wstring(),
					L"PATH=" + std::wstring(windows) + L"\\System32", L"SystemRoot=" + std::wstring(windows), L"TEMP=" + work.wstring(),
					L"TMP=" + work.wstring(), L"USERPROFILE=" + work.wstring(), L"WINDIR=" + std::wstring(windows)})
			{
				environment += line + L'\0';
			}
			PROCESS_INFORMATION pi{};
			bool created = UpdateProcThreadAttribute(
							   info.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &caps, sizeof(caps), nullptr, nullptr) &&
				CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE,
					CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT |
						BELOW_NORMAL_PRIORITY_CLASS,
					environment.data(), work.c_str(), &info.StartupInfo, &pi);
			DWORD error = GetLastError();
			DeleteProcThreadAttributeList(info.lpAttributeList);
			if (!created)
				throw std::runtime_error("Isolated worker startup failed (" + std::to_string(error) + ").");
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

	std::string ReadResponse(const fs::path& path, size_t limit)
	{
		// The response name can be visible while Windows still holds the rename handle.
		Handle handle;
		for (int attempt = 0;; ++attempt)
		{
			handle.value =
				CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
			if (handle.value != INVALID_HANDLE_VALUE)
				break;
			const DWORD error = GetLastError();
			if (attempt >= 10 || (error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION))
			{
				throw std::runtime_error("Cannot open worker response (" + std::to_string(error) + ").");
			}
			Sleep(15);
		}
		BY_HANDLE_FILE_INFORMATION info{};
		Check(GetFileInformationByHandle(handle.value, &info), "Inspecting worker response");
		if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT || info.nFileSizeHigh || info.nFileSizeLow > limit)
			throw std::runtime_error("Invalid worker response.");
		std::string data(info.nFileSizeLow, '\0');
		DWORD bytes = 0;
		Check(ReadFile(handle.value, data.data(), info.nFileSizeLow, &bytes, nullptr) && bytes == data.size(), "Worker response");
		return data;
	}

	Json Response(const fs::path& path)
	{
		std::string data = ReadResponse(path, 4 * 1024 * 1024);
		if (Ember::SensitiveText(data))
			throw std::runtime_error("Worker results may contain credentials.");
		return Json::parse(data);
	}

	Json SimulationSettings(const GameConfig& settings)
	{
		GameConfig game = PlayerAPI::PlaySettings(settings);
		game.compressed = false;
		game.scenes.clear();
		Json data = game;
		data["profile"] = game.graphics.Active().id;
		return data;
	}

	struct Capture
	{
		std::string camera, error;
		Ember::Picture image;

		void Read(const Json& response, const fs::path& path)
		{
			error = response.value("captureError", "");
			if (!error.empty())
				return;
			image.width = response.at("width");
			image.height = response.at("height");
			if (image.width < 1 || image.height < 1 || image.width > 16384 || image.height > 16384 ||
				uint64_t(image.width) * image.height > 32 * 1024 * 1024)
			{
				throw std::runtime_error("Invalid Game frame dimensions.");
			}
			const size_t size = size_t(image.width) * image.height * 4;
			std::string data = ReadResponse(path, size);
			if (data.size() != size)
				throw std::runtime_error("Incomplete Game frame.");
			image.rgba.assign(data.begin(), data.end());
		}
	};

	struct Worker
	{
		uint64_t revision = 0;
		std::string scene;
		Json settings;
		uint64_t resources = 0;
		GameBuilder::PlayAccess folders;
		bool play = false;
		std::mutex mutex;
		Json request, reply;
		std::string playFailure;
		Ember::SimulationPreview preview;
		std::shared_ptr<WindowEmberGameplay::Run> test;
		std::shared_ptr<Capture> capture;
		bool pendingStart = false;
		struct Stage
		{
			fs::path file;
			~Stage()
			{
				std::error_code ec;
				if (!file.empty())
					fs::remove(file, ec);
			}
		} staged;
		BackgroundJob<void> work;

		void CopyAsset(fs::path source)
		{
			staged.file = fs::absolute(".lightsteam") / ("import-" + LS_UUID::Generate() + ".tmp");
			work = BackgroundJobManager::Instance().Start("Copying asset", [this, source = std::move(source)](std::stop_token stop)
			{
				auto progress = [](LARGE_INTEGER size, LARGE_INTEGER copied, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD, HANDLE, HANDLE,
									LPVOID token) -> DWORD
				{
					BackgroundJobManager::ReportProgress(copied.QuadPart, size.QuadPart);
					return static_cast<std::stop_token*>(token)->stop_requested() ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
				};
				const BOOL copied = CopyFileExW(source.c_str(), staged.file.c_str(), progress, &stop, nullptr, COPY_FILE_FAIL_IF_EXISTS);
				if (stop.stop_requested())
					return;
				if (!copied)
					BackgroundJobManager::ReportFailure();
				reply = copied ? Json{{"ok", true}} : Json{{"error", "Could not stage asset."}};
			});
		}

		void Build(GameBuilder::Settings settings, std::unique_ptr<Authoring::Project> scripts)
		{
			work = BackgroundJobManager::Instance().Start("Building game",
				[this, settings = std::move(settings), scripts = std::move(scripts)](std::stop_token stop)
			{
				try
				{
					const std::filesystem::path path = GameBuilder::Package(settings, *scripts, stop);
					reply = {{"ok", true}, {"executable", Projects::Utf8(path)}};
				}
				catch (const std::exception& e)
				{
					if (stop.stop_requested())
						return;
					BackgroundJobManager::ReportFailure();
					reply = {{"error", e.what()}};
				}
			});
		}

		bool Stale(const ModuleScene& current, const GameConfig& game) const
		{
			return revision != Authoring::GetProject().Version() || resources != Resource::Changes() || settings != SimulationSettings(game) ||
				folders != GameBuilder::PlayFolders() || scene != Scripts::Snapshot(current.Authored()).dump();
		}

		bool CaptureFrame(const std::string& camera, Ember::Picture& image)
		{
			std::lock_guard lock(mutex);
			if (work.Ready() || reply.contains("error"))
			{
				if (reply.contains("error"))
					throw std::runtime_error(reply.at("error").get<std::string>());
				throw std::runtime_error("Isolated Play stopped before capture.");
			}
			if (!capture || capture->camera != camera)
			{
				if (!request.is_null())
					return false;
				capture = std::make_shared<Capture>();
				capture->camera = camera;
				request = {{"action", "capture"}, {"args", {{"camera", camera}}}};
				return false;
			}
			if (!capture->error.empty())
			{
				std::shared_ptr<Capture> result = std::exchange(capture, {});
				throw std::runtime_error(result->error);
			}
			if (capture->image.rgba.empty())
				return false;
			image = std::move(capture->image);
			capture.reset();
			return true;
		}

		void Start()
		{
			pendingStart = false;
			std::vector<std::vector<uint8_t>> seeds;
			if (play)
			{
				preview.capture = [this](const std::string& camera, Ember::Picture& image)
				{
					return CaptureFrame(camera, image);
				};
				request["initialFrame"] = Graphics::FrameCount();
				request["feeds"] = Json::array();
				FileSystemProperties* files = FileSystemProperties::Instance();
				for (std::pair<const std::string, Resource*>& idEntry : ResourceProperties::Instance()->resources)
				{
					const std::string& id = idEntry.first;
					Resource*& resource = idEntry.second;
					CameraAsset* asset = dynamic_cast<CameraAsset*>(resource);
					if (!asset || !asset->image || !scene.contains(id))
						continue;
					if (!files->CanAIRead(asset->GetAssetsFile()) || !files->CanUserRead(asset->GetAssetsFile()))
						continue;
					request["feeds"].push_back({{"id", id}, {"frame", asset->lastUpdate}});
					seeds.push_back(Graphics::CaptureTarget(asset->image));
				}
			}
			const char* label = "Compiling C#";
			if (play)
				label = "Isolated Play";
			else if (request.at("action") == "publish_scripts")
				label = "Publishing scripts";
			work = BackgroundJobManager::Instance().Start(label,
				[this, bin = GameFiles::Binaries(), seeds = std::move(seeds)](std::stop_token stop) mutable
			{
				const char* phase = "preparing the sandbox";
				try
				{
					if (stop.stop_requested())
						return;
					Sandbox sandbox;
					sandbox.Prepare();
					if (play)
					{
						phase = "staging the scene and its resources";
						GameBuilder::StagePlay(sandbox.directory / "Game_Data", settings.get<GameConfig>(), request.at("scene"), folders, stop);
						for (size_t i = 0; i < seeds.size(); ++i)
						{
							if (stop.stop_requested())
								return;
							const std::vector<unsigned char>& pixels = seeds[i];
							GameFiles::Write(sandbox.directory / ("feed" + std::to_string(i)),
								std::string(reinterpret_cast<const char*>(pixels.data()), pixels.size()));
						}
						seeds.clear();
					}
					phase = "launching the worker";
					sandbox.Launch(stop, bin);
					phase = "waiting for the worker response";
					for (int seq = 0; !stop.stop_requested();)
					{
						Json next;
						std::shared_ptr<Capture> ticket;
						{
							std::lock_guard lock(mutex);
							next = std::exchange(request, Json{});
							if (next.is_object() && next.at("action") == "capture")
								ticket = capture;
						}
						if (next.is_null())
						{
							Sleep(15);
							continue;
						}
						if (!seq && test)
							next["spectator"] = test->feed.Share(sandbox.process.value);
						const std::string suffix = std::to_string(++seq);
						GameFiles::Replace(sandbox.directory / ("command" + suffix), next.dump());
						const std::filesystem::path file = sandbox.directory / "work" / ("response" + suffix);
						std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + 60s;
						while (!fs::exists(file))
						{
							if (stop.stop_requested())
								break;
							if (std::chrono::steady_clock::now() > deadline)
								throw std::runtime_error("Worker timed out.");
							if (WaitForSingleObject(sandbox.process.value, 15) == WAIT_OBJECT_0 && !fs::exists(file))
							{
								DWORD code = 0;
								GetExitCodeProcess(sandbox.process.value, &code);
								throw std::runtime_error("Worker exited (" + std::to_string(code) + ").");
							}
						}
						if (stop.stop_requested())
							break;
						nlohmann::json result = Response(file);
						if (ticket && result.value("ok", false))
						{
							Capture completed;
							completed.Read(result, sandbox.directory / "work/frame");
							std::lock_guard lock(mutex);
							ticket->error = std::move(completed.error);
							ticket->image = std::move(completed.image);
							continue;
						}
						std::lock_guard lock(mutex);
						reply = std::move(result);
						if (reply.contains("error") || !reply.value("ok", false))
						{
							BackgroundJobManager::ReportFailure();
							break;
						}
						if (!play)
							break;
					}
				}
				catch (const std::exception& e)
				{
					if (stop.stop_requested())
						return;
					BackgroundJobManager::ReportFailure();
					std::lock_guard lock(mutex);
					reply = {{"error", std::string("Isolated check stopped. ") + e.what()}};
					if (play)
					{
						if (const Ember::EditorIssue* issue = dynamic_cast<const Ember::EditorIssue*>(&e))
							playFailure = issue->what();
						else
							playFailure = std::string("Isolated Play failed while ") + phase + ". See the step result for details.";
					}
				}
			});
		}
	};

	struct Workers
	{
		std::map<int, std::unique_ptr<Worker>> active;
		std::vector<std::unique_ptr<Worker>> retiring;

		void Cancel(int id, bool stopped = false)
		{
			for (std::map<int, std::unique_ptr<Worker>>::iterator it = active.begin(); it != active.end();)
			{
				if (id && it->first != id)
				{
					++it;
					continue;
				}
				if (WindowEmberGameplay::Run* test = it->second->test.get())
				{
					test->ended = true;
					const std::string_view status = test->status;
					test->status = stopped || status == "Starting" || status == "Running" ? "Stopped" : "Completed";
				}
				BackgroundJob<void>& work = it->second->work;
				if (work.Valid() && !work.Ready())
				{
					work.Cancel();
					retiring.push_back(std::move(it->second));
				}
				it = active.erase(it);
			}
			std::erase_if(retiring, [](std::unique_ptr<Worker>& worker)
			{
				return worker->work.Ready();
			});
		}
	};
}

void ModuleEditor::ConnectBackground(Ember::Executor& api)
{
	std::shared_ptr<Workers> workers = std::make_shared<Workers>();
	api.beginTask = [this]
	{
		gameplay->Clear();
	};
	std::function<void()> afterPresent = std::move(app->renderer3D->afterPresent);
	app->renderer3D->afterPresent = [workers, afterPresent]
	{
		for (std::pair<const int, std::unique_ptr<Worker>>& idEntry : workers->active)
		{
			std::unique_ptr<Worker>& worker = idEntry.second;
			if (!worker->pendingStart)
				continue;
			try
			{
				worker->Start();
			}
			catch (const std::exception& e)
			{
				worker->reply = {{"error", e.what()}};
			}
		}
		if (afterPresent)
			afterPresent();
	};
	api.simulation = [this, workers](int id) -> Ember::SimulationPreview*
	{
		if (!workers->active.contains(id))
			return {};
		Worker& worker = *workers->active.at(id);
		if (!worker.play)
			return {};
		if (worker.Stale(*app->scene, projectSettings->settings.game))
		{
			throw std::runtime_error("Simulation is stale. Repeat Play before capturing.");
		}
		return worker.preview.capture ? &worker.preview : nullptr;
	};
	api.cancelWork = [this, workers](int id)
	{
		workers->Cancel(id);
		if (!id)
			perspectives.clear();
		else
			perspectives.erase(id);
	};
	api.background = [this, workers, execute = api.execute](int id, Ember::Step& step, Json& output)
	{
		std::string& op = step.action;
		Authoring::Project& project = Authoring::GetProject();
		ModuleScene& scene = *app->scene;
		std::map<int, std::unique_ptr<Worker>>& active = workers->active;
		const bool saving = op == "save_code" && step.args.value("path", "").ends_with(".cs");
		const bool compile = op == "compile" && (!step.args.contains("path") || step.args.value("path", "").ends_with(".cs"));
		const bool start = op == "play";
		const bool build = op == "build";
		const bool containedPublish = op == "publish_scripts" && project.Contained();
		if (op == "publish_scripts" && !containedPublish)
		{
			if (!step.started)
			{
				if (project.Busy())
					return false;
				const Authoring::Result started = project.Compile();
				if (!started.ok)
					throw std::runtime_error(started.Message());
				step.waitingFor = "Publishing approved scripts";
				step.started = true;
			}
			if (project.Busy())
				return false;
			const nlohmann::ordered_json status = project.Status();
			if (!status.value("current", false) || project.awaitingPublication)
			{
				if (step.inputRevision == project.Version())
					ReportCompilerErrors(status.at("diagnostics"));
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
				std::unique_ptr<Worker> job = std::make_unique<Worker>();
				fs::create_directories(".lightsteam");
				job->CopyAsset(Projects::FromUtf8(step.args.at("source").get<std::string>()));
				active[id] = std::move(job);
				step.waitingFor = "Copying asset";
				step.started = true;
				return false;
			}
			Worker& job = *active.at(id);
			if (!job.work.Ready())
				return false;
			if (!job.reply.value("ok", false))
				throw std::runtime_error("Could not stage asset.");
			step.importStage = Projects::Utf8(job.staged.file);
			output = execute(step);
			workers->Cancel(id);
			return true;
		}
		if (build && !step.started)
		{
			if (step.args.value("run", false))
				throw std::runtime_error("Use build without run and test with isolated Play.");
			if (!projectSettings->loaded || projectSettings->dirty || projectSettings->pendingInput)
			{
				throw std::runtime_error("Finish the pending Project Settings edit first.");
			}
			if (projectSettings->settings.game.graphics.pipeline != ProjectGraphicsPipeline())
				throw std::runtime_error("Restart the engine to activate the selected rendering pipeline before building.");
			std::unique_ptr<Authoring::Project> scripts = project.ExportSnapshot();
			workers->Cancel(id);
			std::unique_ptr<Worker> job = std::make_unique<Worker>();
			job->revision = project.Version();
			job->Build(projectSettings->settings, std::move(scripts));
			active[id] = std::move(job);
			step.waitingFor = "Packaging saved game content";
			step.started = true;
			return false;
		}
		if (op == "stop")
		{
			workers->Cancel(id, true);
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
		else if (!build && !saving && !compile && !start && !containedPublish && op != "pause" && op != "resume" && op != "tick" &&
			op != "game_state")
			return true;
		if (!step.started)
		{
			Json command = {{"action", saving ? "compile" : op}, {"args", step.args}};
			if (start || compile || saving || containedPublish)
			{
				workers->Cancel(id);
				std::unique_ptr<Worker> worker = std::make_unique<Worker>();
				worker->play = start;
				worker->revision = project.Version();
				command["files"] = project.Documents();
				if (start)
				{
					worker->scene = Scripts::Snapshot(scene.Authored()).dump();
					worker->settings = SimulationSettings(projectSettings->settings.game);
					worker->folders = GameBuilder::PlayFolders();
					worker->resources = Resource::Changes();
					command["viewport"] = worker->settings;
					const ImVec2 size = gameView->DisplaySize();
					const ImVec2 resolution = gameView->Resolution();
					if (size.x > 0 && size.y > 0 && resolution.x > 0 && resolution.y > 0)
					{
						command["viewport"]["width"] = int(size.x);
						command["viewport"]["height"] = int(size.y);
						command["resolution"] = {int(resolution.x), int(resolution.y)};
					}
					command["scene"] = scene.PlaySnapshot();
					command["path"] = scene.Path(true);
					worker->test = gameplay->StartTest(id, step.workerName);
				}
				worker->request = std::move(command);
				if (start && !Graphics::BetweenFrames())
					worker->pendingStart = true;
				else
				{
					try
					{
						worker->Start();
					}
					catch (...)
					{
						if (worker->test)
						{
							worker->test->ended = true;
							worker->test->result = "Failed";
						}
						throw;
					}
				}
				active[id] = std::move(worker);
			}
			else
			{
				if (!active.contains(id) || !active.at(id)->play)
					throw Ember::EditorIssue("Start isolated Play first.");
				Worker& worker = *active.at(id);
				std::lock_guard lock(worker.mutex);
				if (worker.test && (op == "resume" || op == "tick"))
					worker.test->status = "Running";
				worker.capture.reset();
				worker.request = std::move(command);
			}
			step.started = true;
			step.waitingFor = "Running an isolated check";
			return false;
		}
		if (!active.contains(id))
			throw Ember::EditorIssue("Isolated check was cancelled.");
		Worker& worker = *active.at(id);
		if (!worker.play && !worker.work.Ready())
			return false;
		{
			std::lock_guard lock(worker.mutex);
			if (worker.reply.is_null())
				return false;
			// A failed Play session is already cleaning up its sandbox. Let it finish as a failure.
			if (worker.play && !worker.reply.value("ok", false) && worker.work.Valid() && !worker.work.Ready())
				return false;
			output = std::exchange(worker.reply, Json{});
			if (worker.play && output.contains("error"))
			{
				step.playFailure = worker.playFailure.empty() ? "Isolated Play worker reported an error. See the step result for details."
															: worker.playFailure;
			}
		}
		step.waitingFor.clear();
		const uint64_t revision = worker.revision;
		const bool stale = worker.play ? worker.Stale(scene, projectSettings->settings.game) : revision != project.Version();
		if (WindowEmberGameplay::Run* test = worker.test.get())
		{
			test->seconds = output.value("gameTime", test->seconds);
			test->status = output.value("paused", false) ? "Paused" : "Waiting";
			const std::string verification = output.contains("verification") ? output.at("verification").value("status", "") : "";
			if (!output.value("ok", false) || output.value("scriptErrors", 0) || verification == "failed")
				test->result = "Failed";
			else if (!test->result && (stale || verification == "unverified"))
				test->result = "Unverified";
		}
		if (!worker.play || stale || !output.value("ok", false))
			workers->Cancel(id);
		if (stale && !output.contains("error"))
			throw Ember::EditorIssue(
				"Inputs changed during testing. Ignore the result, inspect the latest changes and repeat the affected check.");
		if (output.contains("error"))
			throw std::runtime_error((saving ? std::string("Saved. ") : std::string{}) + output.at("error").get<std::string>());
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
		if (saving)
			output["saved"] = true;
		if (containedPublish)
		{
			const Authoring::Result published = project.Publish(revision, output);
			if (!published.ok)
				throw std::runtime_error(published.Message());
			output = "Published";
		}
		return true;
	};
}

std::unique_ptr<Application> Ember::StartPlay(const nlohmann::ordered_json& request, const std::string& assembly)
{
	const nlohmann::ordered_json& viewport = request.at("viewport");
	GameConfig config = viewport.get<GameConfig>();
	if (viewport.contains("profile"))
		config.graphics.Select(viewport.at("profile"));
	PlayerAPI::Configure(config);
	std::unique_ptr<Application> app = std::make_unique<Application>(nullptr);
	app->renderer3D->initialFrame = request.at("initialFrame").get<uint64_t>();
	if (!app->Init(true))
		throw std::runtime_error("Cannot initialize offscreen Play.");
	const std::array<int, 2> size = request.value("resolution", std::array<int, 2>{config.width, config.height});
	app->renderer3D->offscreenSize = float2(float(size[0]), float(size[1]));
	CameraProperties::Instance()->gameView.ResizeTarget(app->renderer3D->offscreenSize);
	if (request.contains("feeds"))
	{
		size_t index = 0;
		for (const nlohmann::ordered_json& feed : request.at("feeds"))
		{
			CameraAsset* asset = CameraAsset::Find(feed.at("id"), RESOURCE_TYPE::RENDER_TEXTURE);
			const std::filesystem::path file = fs::path("..") / ("feed" + std::to_string(index++));
			if (!asset)
				continue;
			std::string data = GameFiles::Read(file);
			asset->RestoreImage({reinterpret_cast<const uint8_t*>(data.data()), data.size()}, feed.at("frame"));
		}
	}
	app->scene->RelocateScene("", request.at("path"));
	app->scene->Play(request.at("scene"), {}, assembly);
	return app;
}

Ember::Picture Ember::CapturePlay(Application& app, const std::string& cameraId)
{
	CameraProperties* views = CameraProperties::Instance();
	GameObject* root = SceneProperties::Instance()->root;
	Renderer* renderer = views->gameView.renderer;
	if (!renderer)
		throw std::runtime_error("Game has no completed frame.");
	Picture image;
	auto read = [&](Graphics::Handle texture)
	{
		image.rgba = Graphics::CaptureCamera(texture, image.width, image.height);
	};
	if (cameraId.empty())
	{
		if (!views->Bound(app.scene->generation) && !app.ui->HasOverlay(root))
			throw std::runtime_error("Game has no active camera.");
		if (views->boundToken && Scripts::HasGameGizmos() && ImGui::GetCurrentContext())
		{
			image.width = int(renderer->size.x);
			image.height = int(renderer->size.y);
			image.rgba = Graphics::CapturePanel(*ImGui::GetDrawData(), image.width, image.height);
		}
		else
			read(renderer->GetTexture());
		return image;
	}

	GameObject* node = Scripts::Find(root, cameraId);
	ComponentCamera* component = node ? node->GetComponent<ComponentCamera>(CAMERA) : nullptr;
	if (!component)
		throw std::runtime_error("No matching Game camera.");
	const CameraOptions& options = component->camera.options;
	if (options.mode == CameraOptions::Mode::Texture)
	{
		CameraAsset* asset = CameraAsset::Find(options.target, RESOURCE_TYPE::RENDER_TEXTURE);
		if (!asset || !asset->image)
			throw std::runtime_error("Camera has no published Render Texture.");
		read(asset->image);
		return image;
	}

	// An explicit camera request isolates one view, without the rest of the Game stack.
	Camera view;
	component->SyncTransform();
	view.CopyView(component->camera);
	view.ResizeTarget(renderer->size);
	view.Fit(int(renderer->size.x), int(renderer->size.y));
	Graphics::Handle target = view.renderer->GetTexture();
	RenderScene scene;
	Renderer::Collect(root, scene);
	Graphics::Frame frame = Graphics::BeginFrame(true);
	if (!frame.Recording())
		throw std::runtime_error("Cannot render the requested camera.");
	Graphics::BeginTarget(target);
	Renderer::DrawStack({&view}, int(renderer->size.x), int(renderer->size.y), scene);
	Graphics::EndTarget();
	Graphics::Present(frame, nullptr);
	read(target);
	return image;
}

int EmberWorkerMain()
{
	Handle token;
	DWORD isolated = 0, bytes = 0;
	BOOL job = FALSE;
	if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value) ||
		!GetTokenInformation(token.value, TokenIsAppContainer, &isolated, sizeof(isolated), &bytes) || !isolated ||
		!IsProcessInJob(GetCurrentProcess(), nullptr, &job) || !job)
		return 2;
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	using Data = Scripts::Json;
	Data input = Data::object();
	std::unique_ptr<Application> app;
	Scripts::syntheticInput = &input;
	Ember::GameplayFeed spectator;
	for (int seq = 1;; ++seq)
	{
		std::string suffix = std::to_string(seq);
		std::filesystem::path file = fs::path("..") / ("command" + suffix);
		while (!fs::exists(file))
		{
			if (app)
				spectator.Sample(*app, false, false);
			Sleep(15);
		}
		Data reply;
		try
		{
			nlohmann::ordered_json request = Data::parse(GameFiles::Read(file));
			std::string action = request.at("action").get<std::string>();
			if (seq == 1)
			{
				nlohmann::ordered_json& files = request.at("files");
				if (!files.empty())
				{
					reply = Scripts::Invoke({{"tool", "compile"}, {"files", files}, {"output", "out"}});
					if (action != "publish_scripts")
						reply.erase("classes");
				}
				else
					reply = {{"ok", true}, {"diagnostics", Data::array()}, {"classes", Data::object()}};
				if (action == "play" && reply.at("ok").get<bool>())
				{
					spectator.Attach(request.value("spectator", uintptr_t(0)));
					app = Ember::StartPlay(request, files.empty() ? "" : "out/GameScripts.dll");
				}
			}
			if (app && action == "capture")
			{
				try
				{
					Ember::Picture image = Ember::CapturePlay(*app, request.at("args").at("camera"));
					GameFiles::Replace("frame", std::string(reinterpret_cast<const char*>(image.rgba.data()), image.rgba.size()));
					reply = {{"ok", true}, {"width", image.width}, {"height", image.height}};
				}
				catch (const std::exception& e)
				{
					if (!Graphics::BetweenFrames())
						throw;
					reply = {{"ok", true}, {"captureError", e.what()}};
				}
			}
			else if (app)
			{
				nlohmann::ordered_json& args = request.at("args");
				std::optional<Ember::PlayChecks> checks;
				if (args.contains("checks"))
					checks.emplace(SceneProperties::Instance()->root, args.at("checks"));
				if (action == "pause")
					GameTime::Pause();
				if (action == "resume")
					GameTime::Unpause();
				if (action == "play" || action == "tick" || action == "resume")
				{
					input = args.value("input", Data::object());
					int frames = std::clamp(args.value("frames", 1), 1, 600);
					for (int i = 0; i < frames; ++i)
					{
						if (app->Step(action == "tick") != UPDATE_CONTINUE)
							throw std::runtime_error("Isolated Play stopped.");
						spectator.Sample(*app, true, i + 1 == frames);
						for (const char* key : {"key", "mouse"})
						{
							if (input.contains(key))
							{
								for (nlohmann::ordered_json& state : input[key])
								{
									if (state == KEY_DOWN)
										state = KEY_REPEAT;
									else if (state == KEY_UP)
										state = KEY_IDLE;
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
				reply = {{"ok", true}, {"isolated", true},
					{"mode", "Isolated Play with the Game renderer, fixed frame steps and silent audio. No runtime scene loading."},
					{"playing", true}, {"paused", GameTime::IsPaused()}, {"frame", GameTime::GetFrameCount()},
					{"time", WorldTime::Get().elapsed}, {"gameTime", GameTime::GetElapsed()}, {"worldTime", WorldTime::Get().elapsed},
					{"worldScale", WorldTime::Get().scale}, {"worldPaused", WorldTime::Get().scale == 0},
					{"droppedTime", WorldTime::Get().droppedTime}, {"messages", Scripts::messages}, {"scriptErrors", Scripts::ErrorCount()},
					{"nodes", Scripts::Snapshot(SceneProperties::Instance()->root)}};
				nlohmann::ordered_json& audio = reply["audio"] = app->audio->Stats();
				nlohmann::ordered_json mixer = app->audio->Mixer();
				for (nlohmann::ordered_json& group : mixer.at("groups"))
					audio["groups"][group.at("id").get<std::string>()] = group.at("volume");
				if (checks)
					reply["verification"] = checks->Evaluate(SceneProperties::Instance()->root, audio);
			}
		}
		catch (const std::exception& e)
		{
			reply = {{"error", e.what()}};
		}
		GameFiles::Replace("response" + suffix, reply.dump(-1, ' ', false, Data::error_handler_t::replace));
		if (!app || reply.contains("error"))
			return 0;
	}
}
