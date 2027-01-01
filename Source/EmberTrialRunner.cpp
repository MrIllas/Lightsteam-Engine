#define NOMINMAX
#include "EmberTrialRunner.h"
#include "Tools/NlohmannUtilities.h"
#include "BackgroundJobManager.h"
#include "EmberPracticeFiles.h"
#include "EmberVault.h"
#include "GameConfig.h"
#include "LSUUID.h"
#include "ProjectCatalog.h"
#include "ProjectCreation.h"
#include "SceneFormat.h"
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace Ember
{
	namespace
	{
		using namespace std::chrono_literals;
		constexpr const char* projectName = "Practice";
		constexpr std::chrono::duration<int64_t> closeTimeout = 10s; // For a stopped editor to remove its sandbox.
		constexpr std::chrono::duration<int, std::ratio<60>> startupAllowance = 5min; // Added to the request's own time limit.

		struct Handle
		{
			HANDLE value = nullptr;
			~Handle()
			{
				if (value)
					CloseHandle(value);
			}
		};

		void Remove(const fs::path& folder)
		{
			std::error_code ignored;
			fs::remove_all(folder, ignored);
		}

		fs::path Executable()
		{
			std::wstring path(32768, L'\0');
			const DWORD size = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
			if (!size || size == path.size())
				throw std::runtime_error("Cannot find the editor executable.");
			path.resize(size);
			return path;
		}

		// The hidden editor and everything it starts end with this process.
		class Process
		{
		public:
			explicit Process(const fs::path& folder)
			{
				job.value = CreateJobObjectW(nullptr, nullptr);
				JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
				limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
				if (!job.value || !SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
				{
					throw std::runtime_error("Cannot contain the practice editor.");
				}
				const std::filesystem::path executable = Executable();
				std::wstring command = L"\"" + executable.wstring() + L"\" --ember-trial \"" + folder.wstring() + L"\"";
				STARTUPINFOW startup{};
				startup.cb = sizeof(startup);
				PROCESS_INFORMATION started{};
				if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
						CREATE_SUSPENDED | CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, folder.c_str(), &startup, &started))
				{
					throw std::runtime_error("Cannot start the practice editor (" + std::to_string(GetLastError()) + ").");
				}
				process.value = started.hProcess;
				const Handle thread{started.hThread};
				if (!AssignProcessToJobObject(job.value, process.value) || ResumeThread(thread.value) == DWORD(-1))
				{
					TerminateProcess(process.value, 1);
					throw std::runtime_error("Cannot contain the practice editor.");
				}
			}

			~Process()
			{
				TerminateJobObject(job.value, 1);
				WaitForSingleObject(process.value, 3000);
			}

			bool Wait(std::chrono::milliseconds time) const
			{
				return WaitForSingleObject(process.value, DWORD(time.count())) == WAIT_OBJECT_0;
			}

			DWORD ExitCode() const
			{
				DWORD code = 0;
				GetExitCodeProcess(process.value, &code);
				return code;
			}

		private:
			Handle job, process;
		};

		void CopyFolder(const fs::path& source, const fs::path& target)
		{
			if (!fs::is_directory(source))
				return;
			fs::create_directory(target);
			for (const std::filesystem::directory_entry& entry :
				fs::recursive_directory_iterator(source, fs::directory_options::follow_directory_symlink))
			{
				BackgroundJobManager::ThrowIfCancelled();
				const std::filesystem::path destination = target / entry.path().lexically_relative(source);
				if (entry.is_directory())
					fs::create_directory(destination);
				else
					fs::copy_file(entry.path(), destination);
			}
		}
	}

	bool DeniedInPractice(const Approvals& approvals, std::string_view key)
	{
		return key.starts_with("vault_") || key == "import_asset" || key == "build" || key == "generate_image" || key == "search_web" ||
			approvals.GetPolicy(key) == Policy::Deny;
	}

	Json TrialApprovals(const Approvals& approvals)
	{
		Json overrides = Json::object();
		for (const Ember::ApprovalRule& rule : approvalRules)
		{
			const bool denied = DeniedInPractice(approvals, rule.key);
			overrides[rule.key] = {{"policy", int(denied ? Policy::Deny : Policy::Automatic)}, {"enabled", true}};
		}
		return {{"global", int(Policy::Automatic)}, {"overrides", std::move(overrides)}};
	}

	TrialRunner::TrialRunner(TrialSetup value) : setup(std::move(value))
	{
		directory = fs::temp_directory_path() / ("Lightsteam-Practice-" + LS_UUID::Generate());
		fs::create_directory(directory);
		try
		{
			Projects::Duplicate(setup.project, directory / "original", projectName, Projects::CopyMode::Practice);
			BackgroundJobManager::ThrowIfCancelled();
		}
		catch (...)
		{
			Remove(directory);
			throw;
		}
	}

	TrialRunner::~TrialRunner()
	{
		Remove(directory);
	}

	Json TrialPreferences(Json data, const TrialSetup& setup)
	{
		// Preferences can change between tries, even in another editor. A profile ID
		// survives a switch to API billing, so verify the selection before using it.
		const Ember::Profile& selected = setup.profile;
		nlohmann::json& profiles = data.at("profiles");
		nlohmann::json::iterator found = std::ranges::find_if(profiles, [&](const Json& item)
		{
			return item.at("id") == selected.id;
		});
		if (found == profiles.end() || found->at("provider") != ProviderName(selected.provider) || found->at("model") != selected.model ||
			found->at("endpoint") != selected.endpoint || found->value("chatGPTAccount", "") != selected.chatGPTAccount)
		{
			throw std::runtime_error("The practice model or connection changed. Start a new practice.");
		}
		nlohmann::json profile = *found;
		SetSavedEffort(profile, selected.reasoning);
		// The hidden editor uses the same Windows account. Never copy credentials
		// or advertise a dormant API key to a subscription run.
		if (UsesPlan(selected.provider))
			profile["hasKey"] = false;
		profiles = Json::array({std::move(profile)});
		data["active"] = selected.id;
		data["enabled"] = true;
		data["approvals"] = TrialApprovals(setup.approvals);
		data.erase("images");
		return data;
	}

	void TrialRunner::StagePreferences(const fs::path& target) const
	{
		fs::create_directory(target);
		nlohmann::json data = TrialPreferences(Json::parse(GameFiles::Read(setup.preferences / "ember.json")), setup);
		GameFiles::Write(target / "ember.json", data.dump(2));
		const std::filesystem::path prices = setup.preferences / "ember-prices.json";
		if (fs::exists(prices))
			fs::copy_file(prices, target / "ember-prices.json");
		const std::filesystem::path skillPath = setup.preferences / "skills.json";
		nlohmann::json skills = fs::exists(skillPath) ? Json::parse(GameFiles::Read(skillPath)) : Json::object();
		// Freeze delegation across the baseline and all candidates. Role profiles stay in the visible editor.
		skills["concurrency"] = setup.workerLimit;
		skills["subagents"] = setup.workerSettings;
		GameFiles::Write(target / "skills.json", skills.dump(2));
		CopyFolder(setup.preferences / "skills", target / "skills");
	}

	void TrialRunner::StageProject(const TrialTask& task, const fs::path& target) const
	{
		if (task.source == TrialSource::Bundled)
		{
			Projects::Create(target, projectName);
			for (const NlohmannUtilities::Item<const nlohmann::json>& nameEntry : task.files.items())
			{
				const std::string& name = nameEntry.key();
				const nlohmann::json& text = nameEntry.value();
				BackgroundJobManager::ThrowIfCancelled();
				const std::filesystem::path path = Native(name);
				if (!name.starts_with("Assets/") || name.contains(".."))
					throw std::runtime_error("Invalid practice file " + name + ".");
				fs::create_directories((target / path).parent_path());
				GameFiles::Write(target / path, text.is_string() ? text.get<std::string>() : text.dump(2));
			}
		}
		else
		{
			Projects::Duplicate(directory / "original", target, projectName, Projects::CopyMode::Practice);
			std::string path = task.scenePath.empty() ? setup.scenePath : task.scenePath;
			if (!SceneFormat::IsAssetPath(path))
				path = TrialFiles::defaultScene;
			if (!task.scene.empty())
			{
				fs::create_directories((target / Native(path)).parent_path());
				GameFiles::Write(target / Native(path), Json{{"GameObjects", Json::parse(task.scene)}}.dump(4));
			}
			if (fs::exists(target / Native(path)))
			{
				fs::create_directories((target / Projects::lastSceneFile).parent_path());
				GameFiles::Write(target / Projects::lastSceneFile, path);
			}
		}
		if (!task.history.empty())
		{
			const Json conversation = {{"title", "Practice"}, {"draft", ""}, {"archiveNumber", 0}, {"attached", Json::array()},
				{"turns", task.history}, {"elapsed", 0}, {"partial", false}};
			fs::create_directories(target / "Ember's Vault");
			GameFiles::Write(
				target / "Ember's Vault/session.json", Json{{"format", 1}, {"files", Json::object()}, {"conversation", conversation}}.dump());
		}
		BackgroundJobManager::ThrowIfCancelled();
		Projects::PrepareEditor(target);
	}

	void TrialRunner::KeepFiles(const TrialTask& task, const fs::path& project, TrialResult& result) const
	{
		if (result.status != TrialResult::Finished || result.scenePath.empty())
			return;
		const std::filesystem::path target = directory / "kept" / LS_UUID::Generate();
		try
		{
			PracticeFiles::Keep(project, task.source == TrialSource::Bundled ? fs::path() : directory / "original", result.scenePath, target);
			result.files = target;
		}
		catch (const std::exception& e)
		{
			result.filesError = e.what();
			Remove(target);
		}
	}

	TrialResult TrialRunner::Run(TrialRequest request, std::stop_token stop) const
	{
		const std::filesystem::path folder = directory / LS_UUID::Generate();
		TrialResult result;
		try
		{
			if (stop.stop_requested())
				throw BackgroundJobCancelled();
			fs::create_directory(folder);
			StagePreferences(folder / TrialFiles::preferences);
			if (stop.stop_requested())
				throw BackgroundJobCancelled();
			StageProject(request.task, folder / TrialFiles::project);
			request.trustInstructions = setup.trustInstructions && request.task.source != TrialSource::Bundled;
			request.workerSession = setup.workerSession;
			GameFiles::Write(folder / TrialFiles::request, SaveTrialRequest(request).dump(-1, ' ', false, Json::error_handler_t::replace));

			if (stop.stop_requested())
				throw BackgroundJobCancelled();
			const Process editor(folder);
			const std::chrono::steady_clock::time_point deadline =
				std::chrono::steady_clock::now() + std::chrono::minutes(request.minutes) + startupAllowance;
			while (!editor.Wait(50ms))
			{
				const bool late = std::chrono::steady_clock::now() > deadline;
				if (!late && !stop.stop_requested())
					continue;
				GameFiles::Write(folder / TrialFiles::stop, "");
				editor.Wait(closeTimeout);
				if (late)
					throw std::runtime_error("The practice editor stopped responding.");
				break;
			}
			if (fs::exists(folder / TrialFiles::result))
				result = ReadTrialResult(Json::parse(GameFiles::Read(folder / TrialFiles::result)));
			else if (stop.stop_requested())
				result.status = TrialResult::Stopped;
			else
				result.error = "The practice editor closed unexpectedly (" + std::to_string(editor.ExitCode()) + ").";
			KeepFiles(request.task, folder / TrialFiles::project, result);
		}
		catch (const BackgroundJobCancelled&)
		{
			result.status = TrialResult::Stopped;
		}
		catch (const std::exception& e)
		{
			result.status = TrialResult::Failed;
			result.error = e.what();
		}
		Remove(folder);
		return result;
	}

	std::function<TrialResult(TrialRequest, std::stop_token)> StartPracticeEditors(const TrialSetup& setup)
	{
		std::shared_ptr<Ember::TrialRunner> runner = std::make_shared<TrialRunner>(setup);
		return [runner](TrialRequest request, std::stop_token stop)
		{
			return runner->Run(std::move(request), stop);
		};
	}
}
