#include "EmberTrialHost.h"
#include "Application.h"
#include "GameConfig.h"
#include "ModuleAI.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "ProjectCreation.h"
#include "SceneFormat.h"
#include "WindowAIChat.h"
#include <algorithm>
#include <format>
#include <stdexcept>

namespace Ember
{
	namespace
	{
		constexpr int actor = 93; // Separates the measurements from the chat's own background work.
		constexpr int loadingFrames = 3;
		constexpr size_t fileLimit = 64 * 1024, changeLimit = 6000, sceneLimit = 6000;

		bool Skipped(const std::string& name)
		{
			return name.ends_with(".meta");
		}

		// Text of small readable files. Other files only show that they changed.
		std::map<std::string, std::string> ReadFiles()
		{
			std::map<std::string, std::string> files;
			for (const std::filesystem::directory_entry& entry : fs::recursive_directory_iterator("Assets"))
			{
				const std::string name = Utf8(entry.path().generic_wstring());
				if (!entry.is_regular_file() || Skipped(name))
					continue;
				const bool readable = (SourceCode(name) || TextFile(name)) && entry.file_size() <= fileLimit;
				files[name] = readable ? GameFiles::Read(entry.path())
									   : std::format("({} bytes, {})", entry.file_size(), entry.last_write_time().time_since_epoch().count());
			}
			if (fs::exists("BuildSettings.json"))
				files["BuildSettings.json"] = GameFiles::Read("BuildSettings.json");
			return files;
		}

		std::string DescribeFiles(const std::map<std::string, std::string>& before, const std::map<std::string, std::string>& after)
		{
			std::string text;
			auto add = [&](const std::string& change, const std::string& name, const std::string& content)
			{
				text += change + " " + name + "\n";
				if (text.size() < changeLimit && !SensitiveText(content))
					text += content.substr(0, changeLimit - text.size()) + "\n";
			};
			for (const std::pair<const std::string, std::string>& nameEntry : after)
			{
				const std::string& name = nameEntry.first;
				const std::string& content = nameEntry.second;
				const std::map<std::string, std::string>::const_iterator old = before.find(name);
				if (old == before.end())
					add("Created", name, content);
				else if (old->second != content)
					add("Changed", name, content);
			}
			for (const std::pair<const std::string, std::string>& nameEntry : before)
			{
				const std::string& name = nameEntry.first;
				if (!after.contains(name))
					text += "Removed " + name + "\n";
			}
			return text;
		}

		Step MakeStep(const std::string& action, Json args)
		{
			Plan plan;
			plan.autoTesting = true;
			const Json step = {{"action", action}, {"args", std::move(args)}};
			AppendPlan(plan, {{"practice", "engine_plan", {{"steps", Json::array({step})}, {"windows", Json::array()}, {"follow_up", false}}}});
			Ember::Step result = std::move(plan.steps.front());
			result.actor = actor;
			result.state = Step::Approved;
			return result;
		}

		bool RunsInBackground(const std::string& action)
		{
			return action == "compile" || action == "publish_scripts" || action == "play" || action == "stop";
		}
	}

	TrialHost::TrialHost(const fs::path& path) : folder(path)
	{
		request = ReadTrialRequest(Json::parse(GameFiles::Read(folder / TrialFiles::request)));
	}

	bool TrialHost::Update(Application& app)
	{
		if (stage == Stage::Finished)
			return false;
		try
		{
			if (stage == Stage::Loading)
			{
				if (++frames >= loadingFrames)
					Begin(app);
			}
			else if (stage == Stage::Setup)
				SetUp();
			else if (stage == Stage::Working)
				Work();
			else if (stage == Stage::Checking)
				CheckNext(app);
		}
		catch (const std::exception& e)
		{
			// Before the request is sent, a failure means that it does not fit this project.
			Finish(stage == Stage::Working || stage == Stage::Checking ? TrialResult::Failed : TrialResult::Unusable, e.what());
		}
		return stage != Stage::Finished;
	}

	void TrialHost::Begin(Application& app)
	{
		Time* time = Time::Instance();
		time->capEnabled = true;
		time->frameCap = 40; // Enough for one plan step per frame without competing with the visible editor.
		window = app.editor->ember;
		chat = &window->chatSession;
		started = std::chrono::steady_clock::now();
		if (fs::exists(Projects::lastSceneFile))
		{
			const std::string expected = GameFiles::Read(Projects::lastSceneFile);
			if (app.scene->CurrentPath() != expected)
				throw std::runtime_error("The starting scene could not be opened. " + app.scene->LastError());
		}
		ModuleAI& ai = *app.editor->ai;
		ai.workerCapacity.JoinPractice(request.workerSession);
		if (!ai.Active())
			throw std::runtime_error("The practice profile could not be loaded.");
		if (!chat->vault.Enabled())
			throw std::runtime_error("The practice conversation could not be loaded.");
		if (request.trustInstructions)
			ai.skills.TrustProject(ai.skills.agents);
		// The original project was not trusted either, so the request runs as it would there.
		else if (!ai.skills.agents.empty())
			throw std::runtime_error("AGENTS.md is not trusted. Review it before practising.");
		if (std::string error = ai.SetHarness(*ai.Active(), &request.harness); !error.empty())
			throw std::runtime_error(error);
		if (std::string error = ai.SetAutoTesting(request.task.autoTesting); !error.empty())
			throw std::runtime_error(error);

		const std::map<std::string, std::string> files = ReadFiles();
		const bool scripts = std::ranges::any_of(files, [](const std::pair<const std::string, std::string>& file)
		{
			return file.first.ends_with(".cs");
		});
		if (scripts)
			setup.push_back(MakeStep("publish_scripts", Json::object()));
		for (const nlohmann::json& step : request.task.setup)
		{
			setup.push_back(MakeStep(step.at("action"), step.at("args")));
		}
		stage = Stage::Setup;
	}

	bool TrialHost::RunStep(Step& step, Json& output)
	{
		Ember::Executor& editor = chat->editor;
		if (!RunsInBackground(step.action))
		{
			output = editor.execute(step);
			return true;
		}
		return editor.prepare(actor, step) && editor.background(actor, step, output);
	}

	void TrialHost::SetUp()
	{
		if (setup.empty())
		{
			Send();
			return;
		}
		Json ignored;
		Ember::Step& step = setup.front();
		try
		{
			if (!RunStep(step, ignored))
				return;
		}
		catch (const std::exception&)
		{
			// The user's scripts may not compile yet. Fixing them can be the request.
			if (step.action != "publish_scripts")
				throw;
		}
		setup.pop_front();
	}

	void TrialHost::Send()
	{
		Ember::Executor& editor = chat->editor;
		evidence.before = Json::parse(editor.authoredScene());
		filesBefore = ReadFiles();
		const std::string selected = request.task.selectedObject;
		if (!selected.empty())
		{
			const bool found = std::ranges::any_of(evidence.before, [&](const Json& object)
			{
				return object.at("UUID") == selected;
			});
			if (!found)
				throw std::runtime_error("The node selected in the original message no longer exists.");
		}
		editor.selection = [selected]
		{
			return selected;
		};
		Ember::Conversation& conversation = chat->Current();
		firstTurn = conversation.turns.size();
		conversation.draft = request.task.request;
		if (!chat->Send())
			throw std::runtime_error("The request could not be sent.");
		const Ember::Turn& turn = conversation.turns.back();
		if (turn.plan.blocked)
			throw std::runtime_error("This request needs window permissions that are off.");
		if (turn.image || turn.localCapture)
			throw std::runtime_error("This request does not use the tuned model.");
		stage = Stage::Working;
	}

	uint64_t TrialHost::UsedTokens() const
	{
		uint64_t total = 0;
		for (const std::pair<const Ember::Day, Ember::ModelUsage>& dayEntry : window->ai.GetUsage().Days())
		{
			const Ember::ModelUsage& models = dayEntry.second;
			for (const std::pair<const Ember::UsageKey, Ember::Usage>& modelEntry : models)
			{
				const Ember::Usage& usage = modelEntry.second;
				total += usage.total;
			}
		}
		return total;
	}

	std::string TrialHost::CheckLimits()
	{
		cancelled = true;
		if (fs::exists(folder / TrialFiles::stop))
			return "Stopped.";
		if (request.tokenLimit && UsedTokens() >= request.tokenLimit)
			return "Token limit reached.";
		cancelled = false;
		if (std::chrono::steady_clock::now() - started > std::chrono::minutes(request.minutes))
		{
			return std::format("Not finished after {} minutes.", request.minutes);
		}
		return {};
	}

	void TrialHost::Work()
	{
		Ember::Conversation& conversation = chat->Current();
		if (interruption.empty())
			interruption = CheckLimits();
		if (!interruption.empty())
			chat->Stop();
		else
		{
			// Nobody can answer here. Everything allowed was approved in advance.
			Ember::Team* team = chat->ActiveTeam();
			if (team && !team->closed)
			{
				for (const std::unique_ptr<Ember::Worker>& worker : team->workers)
				{
					if (!worker->Active())
						continue;
					if (worker->chat.task && worker->chat.task->state == Checklist::Waiting)
					{
						chat->ControlWorker(worker->name, "cancel");
					}
					else if (worker->chat.Waiting())
						chat->WorkerApproval(worker->name, false);
				}
			}
			Ember::Plan& plan = conversation.turns.back().plan;
			if (!conversation.job && plan.Pending() && plan.steps[plan.next].state == Step::Waiting)
				chat->Approve(false);
			if (conversation.Busy() || chat->dispatchRequested || chat->resumeRequested)
				return;
			if (team && !team->closed && team->Pending() && conversation.task && conversation.task->state == Checklist::Running)
			{
				return;
			}
		}
		CollectConversation();
		if (cancelled)
		{
			Finish(TrialResult::Stopped, interruption);
			return;
		}
		if (const std::string& reason = conversation.turns.back().providerError; !reason.empty())
		{
			// This editor's Console disappears with it, so the result carries the reason.
			Finish(TrialResult::ProviderFailed, reason);
			return;
		}
		Measure();
	}

	void TrialHost::CollectConversation()
	{
		const Ember::Conversation& conversation = chat->Current();
		std::vector<Step> steps;
		bool shared = false;
		auto collect = [&](const Turn& turn, const std::string& worker)
		{
			std::chrono::steady_clock::time_point time = turn.started;
			for (const Ember::Step& step : turn.plan.steps)
			{
				if (step.activeSince > time)
					time = step.activeSince;
				steps.push_back(step);
				steps.back().activeSince = time;
				steps.back().workerName = worker;
			}
		};
		for (size_t i = firstTurn; i < conversation.turns.size(); ++i)
		{
			const Ember::Turn& turn = conversation.turns[i];
			result.requests += turn.requests;
			collect(turn, {});
			if (turn.team)
			{
				shared = true;
				for (const std::unique_ptr<Ember::Worker>& worker : turn.team->workers)
				{
					for (const Ember::Turn& child : worker->chat.turns)
						collect(child, worker->name);
				}
			}
			for (const std::string* text : {&turn.progress, &turn.messages.assistant})
			{
				if (text->empty())
					continue;
				if (!result.answer.empty())
					result.answer += "\n\n";
				result.answer += *text;
			}
		}
		// A later successful check can resolve an earlier failure by a different worker.
		if (shared)
			std::ranges::stable_sort(steps, {}, &Step::activeSince);
		for (const Ember::Step& step : steps)
		{
			Json entry = {{"action", step.action}, {"args", step.args}, {"result", step.result}, {"failed", step.state == Step::Failed},
				{"skipped", step.state == Step::Skipped}};
			if (!step.workerName.empty())
				entry["worker"] = step.workerName;
			result.steps.push_back(std::move(entry));
		}
		result.failures = TrialChecks::RemainingFailures(steps);
		result.error = interruption.empty() ? conversation.turns.back().error : interruption;
		if (result.error.empty() && conversation.task && conversation.task->state == Checklist::Paused)
		{
			result.error = "Unfinished checklist. " + conversation.task->reason;
		}
		if (!result.error.empty())
			result.failures.insert(result.failures.begin(), result.error);
		result.elapsedMs = int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
	}

	void TrialHost::Measure()
	{
		evidence.after = Json::parse(chat->editor.authoredScene());
		evidence.answer = result.answer;
		evidence.read = [](const std::string& path)
		{
			return GameFiles::Read(Native(path));
		};
		result.sceneChanges = TrialChecks::DescribeChanges(evidence.before, evidence.after, sceneLimit);
		result.fileChanges = DescribeFiles(filesBefore, ReadFiles());
		for (const nlohmann::json& check : request.task.checks)
		{
			if (TrialChecks::NeedsEditor(check))
				checks.push_back(check);
			else
				result.checks.push_back(TrialChecks::Evaluate(check, evidence));
		}
		stage = Stage::Checking;
	}

	Step TrialHost::CheckStep(const Json& check) const
	{
		if (check.at("type") == "compiles")
			return MakeStep("compile", Json::object());
		nlohmann::json args = check;
		args.erase("type");
		args.erase("name");
		for (nlohmann::json& measurement : args.at("checks"))
		{
			// Practice tasks name their nodes. Play needs the ID.
			NormalizeNodeArgument(measurement);
			const std::string name = measurement.at("node").get<std::string>();
			const std::vector<nlohmann::json> found = TrialChecks::Find(evidence.after, name);
			if (found.size() != 1)
				throw std::runtime_error(std::format("{} nodes are named {}.", found.size(), name));
			measurement["node"] = found.front().at("UUID");
		}
		return MakeStep("play", std::move(args));
	}

	TrialChecks::Outcome TrialHost::CheckPlay(const Json& check, const Json& measured) const
	{
		TrialChecks::Outcome outcome{TrialChecks::Name(check)};
		if (check.at("type") == "compiles")
		{
			outcome.passed = true;
			return outcome;
		}
		const nlohmann::json& report = measured.at("verification");
		outcome.passed = report.at("status") == "passed" && report.at("scriptErrors") == 0;
		for (const nlohmann::json& item : report.at("checks"))
		{
			if (item.at("status") != "passed")
				outcome.detail += std::format("{} was {}. ", item.at("property").get<std::string>(), item.at("actual").dump());
		}
		return outcome;
	}

	void TrialHost::SaveScene(std::string path)
	{
		if (evidence.before == evidence.after && filesBefore == ReadFiles())
			return;
		if (!SceneFormat::IsAssetPath(path))
			path = TrialFiles::defaultScene;
		GameFiles::Write(Native(path), Json{{"GameObjects", evidence.after}}.dump(4));
		result.scenePath = path;
	}

	void TrialHost::CheckNext(Application& app)
	{
		if (checks.empty())
		{
			SaveScene(app.scene->Path(true));
			Finish(TrialResult::Finished, result.error);
			return;
		}
		const nlohmann::json& check = checks.front();
		TrialChecks::Outcome outcome{TrialChecks::Name(check)};
		try
		{
			if (!checking)
				checking = CheckStep(check);
			Json measured;
			if (!RunStep(*checking, measured))
				return;
			outcome = CheckPlay(check, measured);
		}
		catch (const std::exception& e)
		{
			outcome.detail = e.what();
		}
		result.checks.push_back(std::move(outcome));
		checking.reset();
		checks.pop_front();
	}

	void TrialHost::Finish(TrialResult::Status status, const std::string& error)
	{
		stage = Stage::Finished;
		result.status = status;
		result.error = error;
		if (window)
		{
			if (chat->Current().Busy())
				chat->Stop();
			window->ai.Update(); // Counts a request that ended in this frame.
			result.usage.clear();
			for (const std::pair<const Ember::Day, Ember::ModelUsage>& dayEntry : window->ai.GetUsage().Days())
			{
				const Ember::ModelUsage& models = dayEntry.second;
				for (const std::pair<const Ember::UsageKey, Ember::Usage>& modelEntry : models)
				{
					const Ember::UsageKey& model = modelEntry.first;
					const Ember::Usage& usage = modelEntry.second;
					result.usage[model].Add(usage);
				}
			}
		}
		GameFiles::Write(folder / TrialFiles::result, SaveTrialResult(result).dump(-1, ' ', false, Json::error_handler_t::replace));
	}
}

namespace Ember
{
	fs::path TrialHost::Preferences() const
	{
		return folder / TrialFiles::preferences;
	}

	fs::path TrialHost::Project() const
	{
		return folder / TrialFiles::project;
	}
}
