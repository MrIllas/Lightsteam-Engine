#define NOMINMAX
#include "EmberTrialRunner.h"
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
		constexpr auto projectName = "Practice";
		constexpr auto closeTimeout = 10s; // For a stopped editor to remove its sandbox.
		constexpr auto startupAllowance = 5min; // Added to the request's own time limit.

		struct Handle
		{
			HANDLE value = nullptr;
			~Handle()
			{
				if (value) CloseHandle(value);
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
			if (!size || size == path.size()) throw std::runtime_error("Cannot find the editor executable.");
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
				const auto executable = Executable();
				auto command = L"\"" + executable.wstring() + L"\" --ember-trial \"" + folder.wstring() + L"\"";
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

		bool ReachesOutside(std::string_view rule)
		{
			return rule == "import_asset" || rule == "build" || rule == "generate_image";
		}

		void CopyFolder(const fs::path& source, const fs::path& target)
		{
			if (fs::is_directory(source)) fs::copy(source, target, fs::copy_options::recursive);
		}
	}

	Json TrialApprovals(const Approvals& approvals)
	{
		Json overrides = Json::object();
		for (const auto& rule : approvalRules)
		{
			const bool denied = ReachesOutside(rule.key) || approvals.GetPolicy(rule.key) == Policy::Deny;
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
			const auto original = directory / "original";
			Projects::Duplicate(setup.project, original, projectName, false);
			// Ember must not copy the answers of an earlier practice.
			fs::remove_all(original / Native(PracticeFiles::folder));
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

	void TrialRunner::StagePreferences(const fs::path& target) const
	{
		fs::create_directory(target);
		auto data = Json::parse(GameFiles::Read(setup.preferences / "ember.json"));
		Json profiles = Json::array();
		for (const auto& profile : data.at("profiles"))
		{
			if (profile.at("id") == setup.profile) profiles.push_back(profile);
		}
		if (profiles.empty()) throw std::runtime_error("The tuned profile no longer exists.");
		SetSavedEffort(profiles.front(), setup.effort);
		// API keys stay in Windows Credential Manager. Only their profile is copied.
		data["profiles"] = std::move(profiles);
		data["active"] = setup.profile;
		data["enabled"] = true;
		data["approvals"] = TrialApprovals(setup.approvals);
		data.erase("images");
		GameFiles::Write(target / "ember.json", data.dump(2));
		for (const char* file : {"ember-prices.json", "skills.json"})
		{
			if (fs::exists(setup.preferences / file)) fs::copy_file(setup.preferences / file, target / file);
		}
		CopyFolder(setup.preferences / "skills", target / "skills");
	}

	void TrialRunner::StageProject(const TrialTask& task, const fs::path& target) const
	{
		if (task.source == TrialSource::Bundled)
		{
			Projects::Create(target, projectName);
			for (const auto& [name, text] : task.files.items())
			{
				const auto path = Native(name);
				if (!name.starts_with("Assets/") || name.contains("..")) throw std::runtime_error("Invalid practice file " + name + ".");
				fs::create_directories((target / path).parent_path());
				GameFiles::Write(target / path, text.is_string() ? text.get<std::string>() : text.dump(2));
			}
		}
		else
		{
			Projects::Duplicate(directory / "original", target, projectName, false);
			auto path = task.scenePath.empty() ? setup.scenePath : task.scenePath;
			if (!SceneFormat::IsAssetPath(path)) path = TrialFiles::defaultScene;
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
			GameFiles::Write(target / "Ember's Vault/session.json",
				Json{{"format", 1}, {"files", Json::object()}, {"conversation", conversation}}.dump());
		}
		Projects::PrepareEditor(target);
	}

	void TrialRunner::KeepFiles(const TrialTask& task, const fs::path& project, TrialResult& result) const
	{
		if (result.status != TrialResult::Finished || result.scenePath.empty()) return;
		const auto target = directory / "kept" / LS_UUID::Generate();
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
		const auto folder = directory / LS_UUID::Generate();
		TrialResult result;
		try
		{
			fs::create_directory(folder);
			StagePreferences(folder / TrialFiles::preferences);
			StageProject(request.task, folder / TrialFiles::project);
			request.trustInstructions = setup.trustInstructions && request.task.source != TrialSource::Bundled;
			GameFiles::Write(folder / TrialFiles::request, SaveTrialRequest(request).dump(-1, ' ', false, Json::error_handler_t::replace));

			const Process editor(folder);
			const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(request.minutes) + startupAllowance;
			while (!editor.Wait(50ms))
			{
				const bool late = std::chrono::steady_clock::now() > deadline;
				if (!late && !stop.stop_requested()) continue;
				GameFiles::Write(folder / TrialFiles::stop, "");
				editor.Wait(closeTimeout);
				if (late) throw std::runtime_error("The practice editor stopped responding.");
				break;
			}
			if (fs::exists(folder / TrialFiles::result)) result = ReadTrialResult(Json::parse(GameFiles::Read(folder / TrialFiles::result)));
			else if (stop.stop_requested()) result.status = TrialResult::Stopped;
			else result.error = "The practice editor closed unexpectedly (" + std::to_string(editor.ExitCode()) + ").";
			KeepFiles(request.task, folder / TrialFiles::project, result);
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
		auto runner = std::make_shared<TrialRunner>(setup);
		return [runner](TrialRequest request, std::stop_token stop) { return runner->Run(std::move(request), stop); };
	}
}
