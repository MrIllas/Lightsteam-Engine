#define IMGUI_DEFINE_MATH_OPERATORS
#include "Application.h"
#include "WindowAIChat.h"
#include "EmberMedia.h"
#include "GameConfig.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "PrefabEditor.h"
#include "WindowCodeEditor.h"
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <stdexcept>
#include <utility>
#include <windows.h>

namespace
{
	struct PrefabMode
	{
		bool& mode = ScriptUI::Scene().editingPrefab;
		bool previous = std::exchange(mode, true);
		~PrefabMode() { mode = previous; }
	};

	void Require(bool good, const char* message)
	{
		if (!good) throw std::runtime_error(message);
	}
}

// A private ImGui frame exercises the production chat without touching the saved layout.
void EmberTeamUITest(ModuleAI& ai)
{
	using namespace Ember;
	ModuleAI simulated(ai.app, std::filesystem::current_path() / "TeamUI");
	simulated.Init();
	Profile profile;
	profile.name = "Local";
	profile.provider = Provider::LMStudio;
	profile.endpoint = DefaultEndpoint(profile.provider);
	profile.model = "team-test";
	Require(simulated.Save(profile, {}, false, true).empty() && simulated.Enable(true).empty(), "Could not configure UI fixture");
	WindowAIChat panel(simulated, [] {});
	const auto& original = ai.app->editor->GetChat();
	panel.chatFont = original.chatFont;
	panel.transcript.codeFont = original.transcript.codeFont;
	auto& lead = panel.chatSession.Current();
	auto& turn = lead.turns.emplace_back();
	turn.messages.user = "Create a player controller, enemies and a health bar.";
	turn.web.push_back({"Game physics timestep", "Glow", "Use a fixed physics step.",
		{{"Physics article", "https://example.org/physics"}}, 3600});
	turn.progress = "I'll connect the systems while Spark implements movement.";
	turn.activityBreaks.push_back({0, turn.progress.size()});
	turn.plan.steps.push_back({"wait_team", Json::object()});
	turn.plan.steps.back().waitingFor = "Waiting for the team";
	turn.started = std::chrono::steady_clock::now();
	turn.plan.steps.back().activeSince = turn.started;
	turn.queuedForEditor = true;
	turn.team = std::make_shared<Team>();
	auto& team = *turn.team;
	lead.task.emplace();
	lead.task->title = "Integrate gameplay";
	lead.task->items.push_back({"Connect player and enemy health", "working"});
	lead.task->started = turn.started;
	const char* names[] = {"Spark", "Cinder", "Flare", "Ash", "Blaze", "Glow", "Flicker", "Coal",
		"Kindle", "Torch", "Scorch", "Soot", "Pyre", "Comet", "Tinder", "Wick"};
	const char* actions[] = {"edit_code", "material", "ui", "physics", "animation", "search_docs", "light", "camera",
		"compile", "audio", "generate_image", "assets", "search_web", "play", "diagnostics", "build"};
	for (int i = 0; i < 16; ++i)
	{
		auto& w = *team.workers.emplace_back(std::make_unique<Worker>());
		w.name = names[i];
		w.role = "developer";
		w.model = profile.model;
		w.specialty = i == 0 ? "Gameplay programmer" : i == 2 ? "UI designer" : "Scene designer";
		w.assignment = i == 0 ? "Implement movement and jumping." : "Configure the enemy encounter.";
		w.criteria = "Verify in Play.";
		w.status = i == 2 ? "Paused" : "Running";
		w.requests = 2;
		w.chat.id = i + 100;
		w.chat.worker = &w;
		w.chat.tokens = 902;
		auto& job = w.chat.turns.emplace_back();
		job.started = turn.started;
		job.messages.assistant = "The encounter is ready. I'm waiting for your approval before exporting.";
		auto& step = job.plan.steps.emplace_back();
		step.action = actions[i];
		step.args = Json::object();
		if (i == 0) step.args["path"] = "Assets/Movement.cs";
		if (i == 1 || i == 15)
		{
			step.state = Step::Waiting;
			step.approval = i == 1 ? "Update this material?" : "Export this game?";
			w.status = "Waiting";
			if (i == 15) step.destination = "Build/Prototype";
		}
	}
	auto& spark = *team.workers.front();
	auto& cinder = *team.workers[1];
	auto& wick = *team.workers.back();
	auto& access = cinder.chat.turns.back();
	access.plan.blocked = Ember::Access::Inspector;
	access.error = "Inspector access is required to edit the material.";
	spark.changes.push_back("Edited Assets/Movement.cs");
	team.events.push_back({spark.name, "Assigned movement and jumping", 0, 0, turn.progress.size()});
	team.events.push_back({"Cinder", "Waiting for your approval", 0, 0, turn.progress.size()});
	Require(EmberComposer::Recipient(" @spark, check input", &team) == &spark &&
		EmberComposer::MessageBody(" @spark, check input") == "check input" &&
		!EmberComposer::Recipient("@Sparkle", &team) && !EmberComposer::Recipient("Ask @Spark", &team) &&
		!EmberComposer::Recipient("@[Files: Spark]", &team), "Worker mentions conflict with ordinary chat");
	const auto nav = ImGui::GetCurrentContext()->NavWindow;
	const auto atlas = ImGui::GetLabelIcon("Ember.Tasks");
	Require(atlas != ImTextureID_Invalid, "Ember task animations did not load");
	const auto image = InspectPanel(1680, 900, [&]
	{
		panel.UpdateMascots();
		auto toolbar = [&](const char* title, float width, float y, bool prefab)
		{
			const float side = ImGui::GetFrameHeight() * 1.5f;
			ImGui::SetNextWindowPos({0, y});
			ImGui::SetNextWindowSize({width, 60});
			ImGui::Begin(title, nullptr, ImGuiWindowFlags_NoDecoration);
			ImGui::SetCursorPosY((60 - ImGui::GetFrameHeight()) * .5f);
			float minimum = 0;
			if (prefab)
			{
				PrefabMode mode;
				PrefabEditor::Toolbar(panel.ToolbarReserve(side));
				minimum = ImGui::GetItemRectMax().x;
				panel.Toolbar(side);
			}
			else
			{
				ImGui::SetCursorPosX(width / 2 + side * 1.65f);
				const auto label = "C#  Compiling";
				minimum = ImGui::GetCursorScreenPos().x + ImGui::CalcTextSize(label).x;
				panel.Toolbar(side, label);
			}
			const auto& list = *ImGui::GetWindowDrawList();
			int icons = 0;
			for (const auto& command : list.CmdBuffer)
			{
				if (command.TexRef.GetTexID() != atlas) continue;
				icons += int(command.ElemCount / 6);
				for (unsigned i = 0; i < command.ElemCount; ++i)
				{
					const auto index = command.VtxOffset + list.IdxBuffer[int(command.IdxOffset + i)];
					const auto p = list.VtxBuffer[int(index)].pos;
					Require(p.x >= minimum && p.x < width && p.y >= y && p.y < y + 60,
						"Ember overlaps toolbar controls or leaves the toolbar");
				}
			}
			if (width > 1000) Require(icons == 17, "The wide toolbar lost a worker or its lead");
			else if (prefab) Require(icons > 1, "Prefab editing hid the team");
			else Require(icons > 1 && icons < 17, "The small toolbar did not condense its workers");
			ImGui::End();
		};
		toolbar("##wide", 1680, 0, false);
		toolbar("##narrow", 640, 64, false);
		toolbar("##prefab", 640, 128, true);
		auto chat = [&](const char* title, float x)
		{
			ImGui::SetNextWindowPos({x, 196});
			ImGui::SetNextWindowSize({552, 700});
			ImGui::Begin(title);
			if (panel.chatFont) ImGui::PushFont(panel.chatFont, 16.f);
			panel.DrawConversation();
			if (panel.chatFont) ImGui::PopFont();
			ImGui::End();
		};
		panel.ShowLead();
		panel.approvalName.clear();
		lead.draft.clear();
		chat("Ember Chat", 0);
		Require(panel.approvalName == "Cinder", "The first pending worker approval was lost");
		panel.InspectWorker(team, wick);
		chat("Worker activity", 560);
		Require(panel.approvalName == "Wick", "Selecting a waiting worker lost its approval");
		lead.draft = "@Spark Check jumping on @[Scene Nodes: Player].";
		lead.mentions["@[Scene Nodes: Player]"] = {"Scene Nodes", "player-id"};
		panel.InspectWorker(team, spark, true);
		chat("Recorded changes", 1120);
	});
	Require(nav == ImGui::GetCurrentContext()->NavWindow, "Team test moved editor focus");
	panel.chatSession.WorkerApproval(panel.approvalName, true);
	Require(wick.chat.turns.back().plan.steps.back().state == Step::Approved && !panel.NeedsApproval(wick.chat) &&
		panel.NeedsApproval(cinder.chat) && access.plan.blocked == Ember::Access::Inspector,
		"Approving a worker answered the wrong request");
	Require(panel.SendDraft() && lead.draft.empty() && spark.messages.size() == 1 &&
		spark.messages.back().contains("Check jumping") && spark.chat.mentions == lead.mentions, "The composer did not route the worker instruction");
	Require(!image.rgba.empty(), "Team preview was empty");
	Conversation delegation;
	auto& reply = delegation.turns.emplace_back();
	auto& plan = reply.plan;
	plan.steps.push_back({"team", Json::object()});
	plan.steps.push_back({"spawn_agent", Json::object()});
	plan.steps.push_back({"create_node", Json::object()});
	plan.steps.push_back({"transform", Json::object()});
	for (auto& step : plan.steps)
	{
		step.state = Step::Done;
	}
	plan.steps.front().state = Step::Failed;
	Team delegationTeam;
	delegationTeam.events.push_back({"Spark", "Assigned movement", 0, 1});
	delegationTeam.events.push_back({"Spark", "Started researcher", 0, 2});
	const auto activity = InspectPanel(900, 360, [&]
	{
		ImGui::Begin("##Delegation", nullptr, ImGuiWindowFlags_NoDecoration);
		auto render = [&](bool open)
		{
			ImGui::PushID(delegation.id);
			ImGui::PushID(0);
			ImGui::TreeNodeSetOpen(ImGui::GetID("activity"), open);
			ImGui::PopID();
			ImGui::PopID();
			ImGui::LogToBuffer(0);
			int index = 0;
			bool toggled = false;
			panel.DrawReply(delegation, 0, index, toggled, &delegationTeam);
			std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
			ImGui::LogFinish();
			return text;
		};
		plan.next = plan.steps.size();
		const auto collapsed = render(false);
		ImGui::PushID("expanded");
		const auto expanded = render(true);
		ImGui::PopID();
		ImGui::PushID("updatesOnly");
		plan.next = 0;
		const auto updatesOnly = render(false);
		ImGui::PopID();
		ImGui::End();
		Require(updatesOnly.contains("Team activity (2 updates)") && !updatesOnly.contains("Spark"),
			"Worker updates did not collapse while the first action was pending");
		Require(collapsed.contains("Failed   team") && !collapsed.contains("Spark") && !collapsed.contains("Editor actions"),
			"Collapsed team activity leaked worker updates or hid the failure");
		const auto assigned = expanded.find("Assigned movement");
		const auto started = expanded.find("Started researcher");
		const auto edits = expanded.find("Editor actions (2 actions)");
		Require(expanded.find("Team (1 failed)") < assigned && assigned < started && started < edits && edits != std::string::npos,
			"Opening the activity list lost the team timeline or action count spacing");
	});
	ActivityTimes times{};
	times[size_t(Activity::Program)] = 3600000000ULL;
	times[size_t(Activity::Think)] = 125000000;
	times[size_t(Activity::Compile)] = 27000000;
	times[size_t(Activity::Wait)] = 14500000;
	times[size_t(Activity::Search)] = 700000;
	times[size_t(Activity::Web)] = 3600000;
	lead.timer.Add(times);
	times = {};
	times[size_t(Activity::Program)] = 61000000;
	times[size_t(Activity::ReadCode)] = 66000000;
	times[size_t(Activity::Save)] = 2100000;
	spark.chat.timer.Add(times);
	const auto combined = lead.TeamTimes();
	Require(combined[size_t(Activity::Program)] == 3661000000ULL &&
		combined[size_t(Activity::ReadCode)] == 66000000, "Team time did not combine matching activities exactly once");
	turn.cost = 0.125;
	turn.modelName = "team-test";
	turn.usage.input = 12000;
	turn.usage.cached = 7500;
	auto& usage = lead.context.emplace();
	usage.measured = std::time(nullptr);
	usage.exact = true;
	usage.items = {{ContextKind::Messages, "Chat", 1300}, {ContextKind::Results, "Actions", 2800},
		{ContextKind::Tools, "Scene", 1700}, {ContextKind::System, "Instructions", 2100}};
	const auto tabs = InspectPanel(1152, 460, [&]
	{
		const char* labels[] = {"Context", "Token price", "Time"};
		for (int i = 0; i < 3; ++i)
		{
			ImGui::SetNextWindowPos({float(i * 384 + 4), 4});
			ImGui::SetNextWindowSize({376, 452});
			ImGui::Begin(labels[i], nullptr, ImGuiWindowFlags_NoDecoration);
			auto& bars = ImGui::GetCurrentContext()->TabBars;
			const auto id = ImGui::GetID("##conversationUsage");
			auto* bar = bars.GetByKey(id);
			const bool ready = bar != nullptr;
			if (ready) bar->NextSelectedTabId = bar->Tabs[i].ID;
			panel.composer.context.DrawPopup(simulated, lead);
			bar = bars.GetByKey(id);
			Require(bar && bar->Tabs.Size == 3 && std::string_view(ImGui::TabBarGetTabName(bar, &bar->Tabs[i])) == labels[i],
				"Conversation usage tabs missing or out of order");
			if (ready)
			{
				Require(bar->VisibleTabContentsId == bar->Tabs[i].ID, "Usage tab did not switch");
				int icons = 0;
				for (const auto* child : ImGui::GetCurrentWindow()->DC.ChildWindows)
				{
					for (const auto& command : child->DrawList->CmdBuffer)
					{
						if (command.TexRef.GetTexID() == atlas) icons += int(command.ElemCount / 6);
					}
				}
				Require(icons == (i == 2 ? 8 : 0), "Expected one Ember icon per shared activity on Time only");
			}
			ImGui::End();
		}
	});
	Require(ActionActivity("search_web") == Activity::Web &&
		PhaseActivity(RequestPhase::WebResearch, Activity::Wait) == Activity::Web &&
		ActionActivity("search_docs") != Activity::Web, "Web research has no distinct activity");
	// Ember continues working while the live panel loses its last member and later gains another.
	turn.queuedForEditor = false;
	turn.plan.steps.back().action = "read_code";
	turn.plan.steps.back().args = {{"path", "Assets/Movement.cs"}};
	turn.plan.steps.back().waitingFor.clear();
	const auto roster = InspectPanel(1600, 620, [&]
	{
		auto draw = [&](const char* title, int column, int members)
		{
			panel.UpdateMascots();
			ImGui::SetNextWindowPos({column * 400.f, 0});
			ImGui::SetNextWindowSize({396, 620});
			ImGui::Begin(title);
			const float reserved = panel.ToolbarReserve(20);
			Require(reserved == 36 + members * 17, "Toolbar reserved space for a closed member");
			ImGui::PushID(lead.id);
			const auto id = ImGui::GetID("##team");
			ImGui::PopID();
			panel.DrawConversation();
			int panels = 0, icons = 0;
			for (const auto* child : ImGui::GetCurrentWindow()->DC.ChildWindows)
			{
				if (child->ChildId != id) continue;
				++panels;
				for (const auto& command : child->DrawList->CmdBuffer)
				{
					if (command.TexRef.GetTexID() == atlas) icons += int(command.ElemCount / 6);
				}
			}
			ImGui::End();
			Require(panel.inspectedWorker.empty(), "Closing the inspected worker did not return to Ember");
			Require(panels == (members ? 1 : 0) && icons == (members ? members + 1 : 0),
				"Team panel retained closed members or failed to return on delegation");
		};
		team.closed = false;
		panel.celebrationUntil = ImGui::GetTime() + 1.6;
		spark.status = "Running";
		panel.InspectWorker(team, spark, true);
		for (auto& worker : team.workers) worker->status = "Closed";
		auto& ash = *team.Find("Ash");
		ash.status = "Running";
		draw("One worker remaining", 0, 1);
		ash.status = "Closed";
		draw("Ember alone", 1, 0);
		auto& fresh = *team.workers.emplace_back(std::make_unique<Worker>());
		fresh.name = "Nova";
		fresh.role = "researcher";
		fresh.status = "Running";
		fresh.chat.id = 150;
		fresh.chat.worker = &fresh;
		draw("New delegation", 2, 1);
		team.closed = true;
		draw("Team closed", 3, 0);
		team.workers.pop_back();
	});
	Require(team.Find("Spark") == &spark && lead.TeamTimes() == combined, "Closing workers lost history or time");
	puts("PASS closed workers disappear, solo chat reclaims the panel and new delegation restores it");
	wchar_t directory[1024]{};
	const auto length = GetEnvironmentVariableW(L"LIGHTSTEAM_TEAM_UI_REPORT", directory, 1024);
	if (length && length < 1024)
	{
		WindowAIChat preview(simulated, [] {});
		preview.drawHistory = original.drawHistory;
		preview.chatSession.OpenVault(std::filesystem::current_path() / "TeamUI");
		auto& conversation = preview.chatSession.Current();
		conversation.title = "Conversation title";
		for (bool completed : {true, false})
		{
			auto& response = conversation.turns.emplace_back();
			response.messages.user = completed ? "Check the scene." : "Check the scripts.";
			if (completed) response.messages.assistant = "The scene is ready.";
			response.elapsedMs = 14000;
			response.usage.input = 23937;
			response.usage.output = 294;
			response.effort = "Automatic (Low)";
		}
		const auto chatLayout = InspectPanel(840, 420, [&]
		{
			ImGui::SetNextWindowSize({540, 420});
			ImGui::Begin("Ember Chat");
			if (panel.chatFont) ImGui::PushFont(panel.chatFont, 16.f);
			preview.DrawChat();
			if (panel.chatFont) ImGui::PopFont();
			ImGui::End();
			ImGui::SetNextWindowPos({550, 0});
			ImGui::SetNextWindowSize({290, 240});
			ImGui::Begin("Window options");
			preview.DrawOptions();
			ImGui::End();
		});
		GameFiles::Write(std::filesystem::path(directory) / "EmberChat.png", chatLayout.Png());
		Mascot researcher;
		researcher.Update(team.Find("Pyre")->chat);
		const auto web = InspectPanel(960, 134, [&]
		{
			ImGui::SetNextWindowPos({0, 0});
			ImGui::SetNextWindowSize({960, 134});
			ImGui::Begin("##WebResearch", nullptr, ImGuiWindowFlags_NoDecoration);
			for (unsigned i = 0; i < 12; ++i)
			{
				researcher.Draw({80.f * i + 8, 6}, 64, true, i * 83);
				researcher.Draw({80.f * i + 24, 76}, 32, true, i * 83);
				researcher.Draw({80.f * i + 32, 112}, 16, true, i * 83);
			}
			ImGui::End();
		});
		GameFiles::Write(std::filesystem::path(directory) / "EmberWebResearch.png", web.Png());
		GameFiles::Write(std::filesystem::path(directory) / "EmberTeam.png", image.Png());
		GameFiles::Write(std::filesystem::path(directory) / "EmberRoster.png", roster.Png());
		GameFiles::Write(std::filesystem::path(directory) / "EmberActivity.png", activity.Png());
		GameFiles::Write(std::filesystem::path(directory) / "EmberUsage.png", tabs.Png());
	}
	puts("PASS Context, Token price and Time tabs with shared activity totals");
	puts("PASS Ember toolbar, prefab, 16 workers, approvals, messages, activity and changes");
}
