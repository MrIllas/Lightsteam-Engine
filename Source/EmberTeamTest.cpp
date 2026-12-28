#include "Application.h"
#include "EmberChat.h"
#include "EmberScriptedModel.h"
#include "GameConfig.h"
#include "imgui.h"
#include <atomic>
#include <thread>

namespace
{
	using namespace Ember;

	void Require(bool value, const char* message)
	{
		if (!value) throw std::runtime_error(message);
	}

	Json Command(const std::string& action, const Json& args)
	{
		return {{"action", action}, {"args", args}};
	}

	Json Batch(std::initializer_list<Json> commands)
	{
		auto steps = Json::array();
		for (const auto& command : commands) steps.push_back(command);
		return ScriptedModel::Call("engine_plan", {{"steps", steps}, {"windows", Json::array()}, {"follow_up", true}});
	}

	Profile LocalProfile(ModuleAI& ai, const ScriptedModel& model, const std::string& name, bool active)
	{
		Profile profile;
		profile.name = profile.model = name;
		profile.provider = Provider::LMStudio;
		profile.stream = false;
		profile.endpoint = model.Endpoint();
		Require(ai.Save(profile, {}, false, active).empty(), "Could not save local team test profile");
		return profile;
	}

	template<class Condition>
	void Pump(ModuleAI& ai, ChatSession& chat, Condition complete)
	{
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
		while (!complete())
		{
			ai.Update();
			chat.Sync();
			if (std::chrono::steady_clock::now() >= deadline)
			{
				auto& turn = chat.Current().turns.back();
				fprintf(stderr, "Lead %s %s\n", turn.error.c_str(), turn.messages.assistant.c_str());
				if (auto* team = chat.ActiveTeam())
				{
					for (auto& worker : team->workers)
						fprintf(stderr, "%s %s %s %s\n", worker->name.c_str(), worker->status.c_str(), worker->waitingFor.c_str(), worker->report.c_str());
				}
				throw std::runtime_error("Worker scheduling timed out");
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
	}
}

// Run in the disposable --ember-team-test project with two independent loopback providers.
void EmberTeamTest(Application& app, const Ember::Executor& editor)
{
	using namespace Ember;
	struct FrameRate
	{
		float previous = ImGui::GetIO().Framerate;
		~FrameRate() { ImGui::GetIO().Framerate = previous; }
	} rate;
	ImGui::GetIO().Framerate = 60;
	const auto project = fs::current_path() / "TeamSession";
	fs::create_directories(project);
	const std::string file = "Assets/TeamFixture.cs";
	std::atomic<bool> leadEdited = false, overlap = false;
	int developerCalls = 0, leadCalls = 0, budgetCalls = 0;
	std::atomic<int> researcherCalls = 0;
	std::atomic<int> rounds = 0;
	ScriptedModel developer([&](const Json& posted)
	{
		const auto text = posted.at("messages").dump();
		if (text.contains("You are Cinder"))
		{
			if (!text.contains("assigned to Spark"))
				return Batch({Command("create_script", {{"path", file}, {"text", "WRONG OWNER"}})});
			return ScriptedModel::Say("Respected the other owner's script.");
		}
		if (++developerCalls == 1)
		{
			for (int i = 0; i < 500 && !leadEdited; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
			overlap = leadEdited.load();
			return Batch({Command("create_script", {{"path", file}, {"text", "public class TeamFixture {}"}}),
				Command("save_code", {{"path", file}}), Command("share", {{"message", "Fixture saved"}, {"ready", true}}),
				Command("message_agent", {{"name", "Ember"}, {"message", "Ready for review"}})});
		}
		return ScriptedModel::Say("Implemented the script.");
	});
	ScriptedModel lead([&](const Json& posted)
	{
		const auto text = posted.at("messages").dump();
		if (text.contains("Check shared allowance"))
		{
			if (text.contains("You are Spark")) return ScriptedModel::Say("Resumed within the new allowance.");
			if (++budgetCalls == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team"}}});
			if (budgetCalls == 2) return Batch({Command("spawn_agent", {{"role", "researcher"}, {"task", "Check the allowance"}}),
				Command("wait_team", Json::object())});
			return ScriptedModel::Say("Reviewed the allowance.");
		}
		if (text.contains("You are Spark"))
		{
			if (++researcherCalls == 1) return Batch({Command("create_node", {{"name", "ShouldNeverExist"}})});
			if (researcherCalls == 2) return Batch({Command("spawn_agent", {{"role", "developer"}, {"task", "Nested"}})});
			return Batch({Command("hierarchy", Json::object())});
		}
		if (text.contains("You are Flare"))
		{
			if (!text.contains("public class TeamFixture"))
				return Batch({Command("read_code", {{"path", file}})});
			return ScriptedModel::Say("Verified the fixture.");
		}
		if (text.contains("Only inspect this scene"))
		{
			if (++rounds == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team", "scene"}}});
			if (rounds == 2) return Batch({Command("spawn_agent", {{"role", "researcher"}, {"task", "Read only."}}),
				Command("wait_team", Json::object())});
			return ScriptedModel::Say("Stopped as instructed.");
		}
		if (++leadCalls == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team", "code", "scene"}}});
		if (leadCalls == 2)
		{
			return Batch({Command("spawn_agent", {{"role", "developer"}, {"task", "Write fixture"}, {"resources", {file}}}),
				Command("create_node", {{"name", "TeamTestRoot"}, {"kind", "spatial"}}),
				Command("add_component", {{"node", "TeamTestRoot"}, {"component", "light"}}),
				Command("create_node", {{"name", "TeamTestUI"}, {"kind", "ui"}, {"preset", "Canvas"}}),
				Command("spawn_agent", {{"role", "developer"}, {"task", "Check resource ownership"}}),
				Command("spawn_agent", {{"role", "reviewer"}, {"task", "Verify the fixture"}, {"depends", {"Spark"}}}),
				Command("wait_team", Json::object())});
		}
		return ScriptedModel::Say("Reviewed results.");
	});
	ModuleAI ai(&app, project / "TestPreferences");
	ai.Init();
	LocalProfile(ai, lead, "lead", true);
	const auto coder = LocalProfile(ai, developer, "developer", false);
	ai.skills.developer.Select(&coder);
	ai.skills.concurrency = 1;
	Permissions permissions = 0;
	for (const auto& panel : panels) permissions |= panel.bit;
	Approvals policy;
	policy.overrides["save_code"] = {Policy::Ask, true};
	Require(ai.SetPermissions(permissions).empty() && ai.SetApprovals(policy).empty() && ai.Enable(true).empty(), "Team setup failed");
	ChatSession chat(ai);
	chat.editor = editor;
	chat.OpenVault(project);
	chat.Current().archiveNumber = 900;
	bool recorded = false;
	chat.editor.record = [&](const Conversation& parent, const Step& step, bool begin)
	{
		Require(&parent == &chat.Current(), "Worker split the undo group");
		if (step.action == "create_node" && !begin && step.actor == parent.id) leadEdited = true;
		if (step.workerName == "Spark" && step.action == "save_code") recorded = true;
		if (editor.record) editor.record(parent, step, begin);
	};
	chat.Current().draft = "Delegate the script while creating the scene.";
	Require(chat.Send(), "Could not start the team");
	Pump(ai, chat, [&]
	{
		auto* team = chat.ActiveTeam();
		return !chat.Current().Busy() || (team && team->workers.size() == 3 && team->Find("Spark")->chat.Waiting() &&
			!team->Find("Cinder")->Active() && team->Find("Cinder")->status != "Queued");
	});
	auto* team = chat.ActiveTeam();
	Require(team && team->workers.size() == 3 && overlap && !recorded, "Lead did not work alongside a developer awaiting approval");
	Require(team->Find("Flare")->status == "Queued", "Dependency ran before its milestone");
	auto& other = *team->Find("Cinder");
	if (other.status != "Done") fprintf(stderr, "Cinder %s: %s\n", other.status.c_str(), other.report.c_str());
	Require(other.changes.empty() && other.report.contains("Respected"), "Conflicting developer changed the script");
	Require(chat.SaveVault(), "Could not persist workers");
	{
		ChatSession restored(ai);
		restored.OpenVault(project);
		auto* snapshot = restored.ActiveTeam();
		Require(snapshot && snapshot->workers.size() == 3 && snapshot->Find("Spark")->status == "Paused" &&
			!snapshot->Find("Spark")->chat.Busy() && restored.Current().task && restored.Current().task->state == Checklist::Paused &&
			restored.Current().access.grants.empty(), "Reopened team retained executable work or approval");
	}
	chat.WorkerApproval("Spark", true);
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(team->closed && recorded && team->Find("Spark")->status == "Done" && team->Find("Flare")->report.contains("Verified") &&
		team->board.contains("Fixture saved") && GameFiles::Read(file).contains("class TeamFixture"), "Worker results were lost");
	const auto& turn = chat.Current().turns.back();
	Require(turn.archived && turn.archived->requests == turn.requests && turn.requests > 6 &&
		turn.usage.Total() == 1100ULL * turn.requests, "Worker requests or tokens counted incorrectly");
	Require(editor.authoredScene().contains("TeamTestUI") && editor.authoredScene().contains("TeamTestRoot"), "Lead scene or UI edit missing");
	Require(chat.ArchiveConversation(), "Could not archive team");
	const auto archive = chat.vault.ReadArchive(chat.vault.Archives().front());
	Require(Vault::Transcript(archive, false).contains("Verified the fixture") &&
		Vault::Transcript(archive, true).contains("Ready for review"), "Team archive omitted messages");
	puts("PASS lead and developer overlap, concurrent approvals, ownership, milestone, reviewer, usage, recovery and archive");

	ai.skills.automaticDelegation = false;
	Require(ai.SetRequestLimit(12).empty(), "Could not set a shared request limit");
	chat.Current().draft = "/delegate Only inspect this scene";
	Require(chat.Send(), "Could not start the reader");
	Pump(ai, chat, [&] { return researcherCalls >= 3 || !chat.Current().Busy(); });
	team = chat.ActiveTeam();
	Require(team && team->workers.size() == 1 && !editor.authoredScene().contains("ShouldNeverExist") &&
		team->Find("Spark")->changes.empty(), "Read-only or nested delegation restrictions failed");
	chat.Stop();
	Require(chat.Current().task && chat.Current().task->state == Checklist::Paused &&
		team->Find("Spark")->status == "Paused", "Stop did not pause the team");
	Require(chat.ControlWorker("Spark", "cancel"), "Could not cancel paused worker");
	const auto calls = researcherCalls.load();
	chat.Resume();
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(team->closed && team->Find("Spark")->status == "Cancelled" && researcherCalls == calls,
		"Resume restarted a cancelled worker");
	puts("PASS explicit delegation, read-only and nested delegation enforcement, pause and cancellation");

	Require(chat.ArchiveConversation(), "Could not archive cancelled worker");
	Require(ai.SetRequestLimit(3).empty(), "Could not lower the run limit");
	chat.Current().draft = "/delegate Check shared allowance";
	Require(chat.Send(), "Could not start the limited task");
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	team = chat.ActiveTeam();
	Require(team && chat.Current().task && chat.Current().task->state == Checklist::Paused &&
		chat.Current().task->runRequests == 3 && team->workers.size() == 1 &&
		team->Find("Spark")->status == "Paused" && team->Find("Spark")->requests == 0,
		"Request limit lost a worker or spent the lead reserve");
	Require(ai.SetRequestLimit(8).empty(), "Could not renew the run limit");
	chat.Resume();
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(team->closed && team->Find("Spark")->requests == 1 && team->Find("Spark")->status == "Done" &&
		team->Find("Spark")->report.contains("Resumed"), "Budget pause did not preserve the assignment");
	puts("PASS shared budget, reserved lead request and resuming queued work");
}
