#define IMGUI_DEFINE_MATH_OPERATORS
#include "Application.h"
#include "WindowAIChat.h"
#include "EmberMedia.h"
#include "GameConfig.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "PrefabEditor.h"
#include "WindowCodeEditor.h"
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
		"compile", "audio", "generate_image", "assets", "inspect", "play", "diagnostics", "build"};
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
	wchar_t directory[1024]{};
	const auto length = GetEnvironmentVariableW(L"LIGHTSTEAM_TEAM_UI_REPORT", directory, 1024);
	if (length && length < 1024)
	{
		GameFiles::Write(std::filesystem::path(directory) / "EmberTeam.png", image.Png());
	}
	puts("PASS Ember toolbar, prefab, 16 workers, approvals, messages, activity and changes");
}
