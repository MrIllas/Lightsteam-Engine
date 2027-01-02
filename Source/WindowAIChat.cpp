#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowAIChat.h"
#include "Tools/ImGuiUtilities.h"
#include "Docs.h"
#include "EditorTheme.h"
#include "PugiXml/src/pugixml.hpp"
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>
#include <span>
#include <utility>

namespace
{
	bool JumpToLatestButton()
	{
		const float side = ImGui::GetFrameHeight();
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const ImVec2 center = p + ImVec2(side, side) * .5f;
		const bool clicked = ImGui::InvisibleButton("##latest", {side, side}, ImGuiButtonFlags_EnableNav);
		const bool hover = ImGui::IsItemHovered();
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImU32 color = ImGui::GetColorU32(hover ? ImGuiCol_Text : ImGuiCol_TextDisabled);
		draw->AddRectFilled(p, p + ImVec2(side, side), ImGui::GetColorU32(hover ? ImGuiCol_ButtonHovered : ImGuiCol_Button), side);
		ImGui::RenderArrow(draw, center - ImVec2(1, 1) * (ImGui::GetFontSize() * .5f), color, ImGuiDir_Down);
		ImGui::SetItemTooltip("Jump to latest");
		return clicked;
	}

	struct LiveActivity
	{
		std::string label, elapsed, total;
		bool quiet = false;
	};

	LiveActivity CurrentActivity(const Ember::Conversation& chat);

	void Objectives(const Ember::Checklist& task)
	{
		const float em = ImGui::GetFontSize();
		ImDrawList* draw = ImGui::GetWindowDrawList();
		for (const Ember::Objective& item : task.items)
		{
			const ImVec2 start = ImGui::GetCursorScreenPos();
			const ImVec2 center = start + ImVec2(.56f * em, .5f * em);
			ImU32 ink = ImGui::GetColorU32(ImGuiCol_TextDisabled);
			if (item.status == "done")
			{
				ink = ImGui::GetColorU32(EditorTheme::Success);
				ImVec2 corner = center + ImVec2(-.07f, .2f) * em;
				draw->AddLine(center - ImVec2(.32f, .03f) * em, corner, ink, 2);
				draw->AddLine(corner, center + ImVec2(.33f, -.24f) * em, ink, 2);
			}
			else if (item.status == "blocked")
			{
				ink = ImGui::GetColorU32(EditorTheme::Warning);
				draw->AddCircle(center, em * .33f, ink, 0, 1.5f);
				draw->AddLine(center - ImVec2(.17f, 0) * em, center + ImVec2(.17f, 0) * em, ink, 1.5f);
			}
			else
			{
				if (item.status == "working")
				{
					ink = ImGui::GetColorU32(ImGuiCol_TextLink);
					draw->AddCircleFilled(center, em * .16f, ink);
				}
				draw->AddCircle(center, em * .31f, ink, 0, 1.5f);
			}
			ImGui::Indent(em * 1.35f);
			if (item.status == "done")
				ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			ImGui::TextWrapped("%s", item.label.c_str());
			if (item.status == "done")
				ImGui::PopStyleColor();
			if (ImGui::IsItemHovered())
			{
				ImGui::BeginTooltip();
				ImGui::PushTextWrapPos(22 * em);
				ImGui::TextUnformatted(item.status.c_str());
				if (!item.evidence.empty())
					ImGui::TextUnformatted(item.evidence.c_str());
				ImGui::PopTextWrapPos();
				ImGui::EndTooltip();
			}
			ImGui::Unindent(em * 1.35f);
		}
	}

	float ChecklistHeight(const Ember::Conversation& chat, float available)
	{
		if (!chat.task)
			return 0;
		const Ember::Checklist& task = *chat.task;
		const float row = ImGui::GetFrameHeightWithSpacing();
		float base = row + 7.f + ImGui::GetStyle().ItemSpacing.y;
		if (!chat.Busy())
			base += row;
		float items = task.collapsed ? 0.f : ImMin(6.f, float(task.items.size())) * ImGui::GetTextLineHeightWithSpacing();
		return ImMin(base + items, ImMax(row, available * .55f));
	}

	void DrawChecklist(Ember::ChatSession& chatSession, float height, int limit)
	{
		Ember::Conversation& chat = chatSession.Current();
		Ember::Checklist& task = *chat.task;
		const bool controls = !chat.Busy();
		const bool queued = !task.queued.empty() || !task.queuedFiles.empty();
		const float em = ImGui::GetFontSize();
		if (ImGui::BeginChild("##checklist", {0, height}))
		{
			ImVec2 pos = ImGui::GetCursorScreenPos();
			const float width = ImGui::GetContentRegionAvail().x, row = ImGui::GetFrameHeight();
			if (ImGui::InvisibleButton("##fold", {width, row}, ImGuiButtonFlags_EnableNav))
				task.collapsed = !task.collapsed;
			ImDrawList* draw = ImGui::GetWindowDrawList();
			if (ImGui::IsItemHovered())
			{
				draw->AddRectFilled(pos, pos + ImVec2(width, row), ImGui::GetColorU32(ImGuiCol_HeaderHovered), 4);
				ImGui::SetTooltip("%s\n%s\n%s", task.title.c_str(), task.GetTotals().c_str(), queued ? "Message queued" : task.reason.c_str());
			}
			pos.y += (row - em) / 2;
			ImU32 accent = ImGui::GetColorU32(ImGuiCol_TextLink);
			ImGui::RenderArrow(draw, pos, accent, task.collapsed ? ImGuiDir_Right : ImGuiDir_Down);
			std::string count = std::format("{}/{}  |  {}{}", task.Done(), task.items.size(), Ember::RequestCount(task.runRequests, limit),
				width > 23 * em ? " requests" : " req");
			const float x = pos.x + width - ImGui::CalcTextSize(count.c_str()).x;
			ImGui::DrawCaption(queued ? "Message queued" : task.title, pos + ImVec2(em * 1.2f, 0), x - pos.x - em * 1.7f, ImGuiCol_Text);
			draw->AddText({x, pos.y}, accent, count.c_str());
			const ImVec2 bar = ImGui::GetCursorScreenPos();
			draw->AddRectFilled(bar, bar + ImVec2(width, 3), ImGui::GetColorU32(ImGuiCol_FrameBg), 2);
			if (task.Done())
				draw->AddRectFilled(bar, bar + ImVec2(width * float(task.Done()) / task.items.size(), 3), accent, 2);
			ImGui::Dummy({0, 3});
			if (controls)
			{
				if (!chat.turns.back().plan.blocked && task.state != Ember::Checklist::Waiting)
				{
					ImGui::BeginDisabled(chatSession.Unavailable() != nullptr);
					if (ImGui::SmallButton("Resume"))
						chatSession.Resume();
					ImGui::EndDisabled();
					ImGui::SameLine();
				}
				if (task.state == Ember::Checklist::Waiting || chat.turns.back().plan.blocked)
				{
					if (ImGui::SmallButton("Pause"))
					{
						if (chat.turns.back().plan.blocked)
							chatSession.Dismiss();
						task.SetState(Ember::Checklist::Paused, "Paused");
						if (chatSession.vault.Enabled())
							chatSession.SaveVault();
					}
					ImGui::SameLine();
				}
				if (ImGui::SmallButton("Cancel task"))
				{
					chatSession.CancelTask();
					ImGui::EndChild();
					return;
				}
				ImGui::SameLine();
				ImGui::TextDisabled("%s", task.reason.c_str());
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("%s", task.reason.c_str());
			}
			if (!task.collapsed && ImGui::GetContentRegionAvail().y > 1)
			{
				if (ImGui::BeginChild("##objectives"))
					Objectives(task);
				ImGui::EndChild();
			}
		}
		ImGui::EndChild();
	}

	using Step = Ember::Step;

	std::string ActionName(const Step& step)
	{
		if (step.action == "publish_scripts")
			return "compile and load scripts into the editor";
		std::string name = step.action;
		std::replace(name.begin(), name.end(), '_', ' ');
		const char* target = nullptr;
		if (step.action == "search_web")
			target = "query";
		else if (step.action == "screenshot" || step.action == "show_screenshot")
			target = "window";
		else if (step.action == "create_node" || step.action == "rename_node")
			target = "name";
		else if (step.action == "add_component" || step.action == "remove_component")
			target = "component";
		else if (step.action == "read_code" || step.action == "edit_code" || step.action == "save_code")
			target = "path";
		if (target && step.args.contains(target) && step.args.at(target).is_string())
		{
			name += " " + step.args.at(target).get<std::string>();
		}
		return name;
	}

	std::string LiveAction(const Step& step)
	{
		const std::string& op = step.action;
		if (!step.waitingFor.empty())
			return step.waitingFor;
		if (op == "hierarchy")
			return "Reading scene hierarchy";
		if (op == "inspect")
			return "Inspecting scene object";
		if (op == "assets")
			return "Browsing assets";
		if (op == "save_scene")
			return "Saving scene";
		if (op == "transform")
			return "Updating transform";
		if (op == "create_node" && step.args.contains("name") && step.args.at("name").is_string())
		{
			return "Creating " + step.args.at("name").get<std::string>();
		}
		if (op == "add_component" && step.args.contains("component") && step.args.at("component").is_string())
		{
			return "Adding " + step.args.at("component").get<std::string>();
		}
		if (op == "procedure")
			return std::format("Applying {} scene edits", step.operations.size());
		if (op == "compile")
			return "Checking compilation";
		if (op == "publish_scripts")
			return "Compiling and loading scripts into the editor";
		if (op == "search_docs" || op == "code_api")
			return "Looking up the API";
		if (op == "investigate")
			return "Researching with subagents";
		if (op == "spawn_agent")
			return "Assigning a worker";
		if (op == "wait_team")
			return "Waiting for the team";
		if (op == "message_agent")
			return "Sending a message";
		if (op == "logs" || op == "diagnostics")
			return "Checking diagnostics";
		if (op == "play" || op == "resume" || op == "tick" || op == "game_state")
			return "Testing the game";
		if ((op == "screenshot" || op == "show_screenshot") && step.args.contains("window") && step.args.at("window").is_string())
		{
			return "Inspecting " + step.args.at("window").get<std::string>();
		}
		if (op == "read_code" || op == "save_code" || op == "edit_code")
		{
			std::string verb = op == "read_code" ? "Reading " : op == "save_code" ? "Saving " : "Editing ";
			return verb + (step.args.contains("path") && step.args.at("path").is_string() ? step.args.at("path").get<std::string>() : "code");
		}
		return "Working  ·  " + ActionName(step);
	}

	LiveActivity CurrentActivity(const Ember::Conversation& chat)
	{
		using Clock = std::chrono::steady_clock;
		if (chat.Waiting())
			return {"Waiting for you"};
		if (!chat.Busy())
			return {"Paused"};
		const Ember::Turn& turn = chat.turns.back();
		const std::chrono::steady_clock::time_point now = Clock::now();
		auto duration = [now](Clock::time_point start)
		{
			if (start == Clock::time_point{} || start >= now)
				return Ember::FormatDuration(0);
			return Ember::FormatDuration(std::chrono::duration_cast<std::chrono::seconds>(now - start).count());
		};
		LiveActivity status;
		status.total = chat.task ? Ember::FormatDuration(chat.task->Duration() / 1000) : duration(turn.started);
		if (chat.job)
		{
			const Ember::RequestActivity activity = chat.job->GetActivity();
			status.label = activity.Label(now);
			status.quiet = activity.Quiet(now);
			status.elapsed = duration(activity.started);
		}
		else
		{
			const Ember::Step& step = turn.plan.steps[turn.plan.next];
			if (turn.queuedForEditor && step.waitingFor.empty())
				status.label = "Waiting for the editor";
			else if (step.activeSince == Clock::time_point{})
				status.label = "Next  ·  " + ActionName(step);
			else
				status.label = LiveAction(step);
			status.elapsed = duration(step.activeSince);
		}
		return status;
	}

	void DrawLiveActivity(const Ember::Conversation& chat, const Ember::Mascot& mascot, bool variants, float width, float em)
	{
		const LiveActivity status = CurrentActivity(chat);
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		mascot.Draw(pos, em, variants);
		const ImVec2 start = pos + ImVec2(em * 1.35f, 0);
		const float room = width - (start.x - pos.x);
		std::string timers = status.elapsed + "  ·  " + status.total + " total";
		if (ImGui::CalcTextSize(timers.c_str()).x + 10 * em > room)
			timers = status.elapsed;
		const float timerWidth = ImGui::CalcTextSize(timers.c_str()).x;
		const bool showTimer = timerWidth + 6 * em <= room;
		const float labelWidth = showTimer ? room - timerWidth - em * .6f : room;
		if (status.quiet)
			ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Warning);
		ImGui::DrawCaption(status.label, start, labelWidth, ImGuiCol_Text);
		if (status.quiet)
			ImGui::PopStyleColor();
		if (showTimer)
		{
			ImGui::GetWindowDrawList()->AddText({pos.x + width - timerWidth, pos.y}, ImGui::GetColorU32(ImGuiCol_TextDisabled), timers.c_str());
		}
		ImGui::Dummy({width, em});
	}

	std::string_view GetCategory(const Step& step)
	{
		const std::string& op = step.action;
		if (op == "read_code" || op == "code_api" || op == "search_docs" || op == "code_list" || op == "read_attachment" ||
			op == "skill_file" || op == "load_skill")
			return "Files and APIs";
		if (op == "hierarchy" || op == "inspect" || op == "assets" || op == "about")
			return "Project inspection";
		if (op == "save_code" || op == "edit_code" || op == "create_script" || op == "create_shader" || op == "create_markdown" ||
			op == "create_json" || op == "create_text")
			return "File edits";
		if (op == "compile" || op == "diagnostics" || op == "publish_scripts")
			return "Compilation";
		if (op == "play" || op == "resume" || op == "tick" || op == "stop" || op == "pause" || op == "game_state" || op == "logs")
			return "Game checks";
		if (op == "screenshot" || op == "show_screenshot")
			return "Screenshots";
		if (op == "procedure")
			return "Scene procedure";
		if (op == "search_web")
			return "Web Research";
		if (op == "investigate")
			return "Research";
		if (Ember::TeamCommand(op))
			return "Team";
		if (op == "deliver_file" || op == "generate_image")
			return "Generated files";
		return "Editor actions";
	}

	void DrawStep(const Ember::Turn& turn, size_t i, bool active, bool& toggled)
	{
		const Ember::Step& step = turn.plan.steps[i];
		const char* status = step.state == Step::Done								? "Done"
			: step.state == Step::Failed											? "Failed"
			: step.state == Step::Skipped											? "Skipped"
			: step.state == Step::Waiting											? "Approval"
			: active && turn.queuedForEditor										? "Queued"
			: active && step.activeSince != std::chrono::steady_clock::time_point{} ? "Running"
																					: "Pending";
		if (step.ChecksGameplay() && (step.state == Step::Done || step.state == Step::Failed))
			status = step.PlayVerdict();
		ImGui::PushID(int(i));
		const bool open = ImGui::TreeNodeEx("step", ImGuiTreeNodeFlags_SpanAvailWidth, "%s   %s", status, ActionName(step).c_str());
		toggled |= ImGui::IsItemToggledOpen();
		if (open)
		{
			if (!step.objective.empty())
				ImGui::TextWrapped("Objective   %s", step.objective.c_str());
			if (!step.decision.empty())
				ImGui::TextDisabled("%s", step.decision.c_str());
			if (step.action == "deliver_file" && step.args.contains("name"))
			{
				ImGui::TextWrapped("%s", step.args.at("name").dump().c_str());
			}
			else if (!step.args.empty())
				ImGui::TextWrapped("%s", step.args.dump(2).c_str());
			if (!step.result.empty())
				ImGui::TextWrapped("%s", step.result.c_str());
			if (step.action == "investigate")
			{
				for (const Ember::Research& child : turn.research)
				{
					if (child.step != i)
						continue;
					ImGui::PushID(&child);
					int64_t seconds = child.job
						? std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - child.started).count()
						: child.elapsedMs / 1000;
					const std::string activity = child.job ? child.job->GetActivity().Label(std::chrono::steady_clock::now()) : child.status;
					if (ImGui::TreeNode("research", "Subagent   %s   %s   %s tokens", activity.c_str(), Ember::FormatDuration(seconds).c_str(),
							Ember::TokenCount(child.tokens).c_str()))
					{
						ImGui::TextWrapped("%s", child.assignment.c_str());
						if (!child.findings.empty())
							ImGui::TextWrapped("%s", child.findings.c_str());
						ImGui::TreePop();
					}
					ImGui::PopID();
				}
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}

	std::string GroupTitle(const Ember::Turn& turn, size_t first, size_t end)
	{
		const std::vector<Ember::Step>& steps = turn.plan.steps;
		std::string_view name = GetCategory(steps[first]);
		size_t failed = 0, skipped = 0, unverified = 0, passed = 0;
		std::set<std::string> files;
		for (size_t i = first; i < end; ++i)
		{
			const Ember::Step& step = steps[i];
			if (step.ChecksGameplay() && step.state == Step::Failed && !step.checkFailed)
				++unverified;
			else if (step.state == Step::Failed)
				++failed;
			if (step.ChecksGameplay() && step.state == Step::Done)
				++passed;
			skipped += step.state == Step::Skipped;
			if (name == "File edits" && step.args.contains("path"))
				files.insert(step.args.at("path").dump());
		}
		std::string title(name);
		if (!failed && !skipped && !unverified)
		{
			if (name == "Files and APIs")
				title = "Explored files and APIs";
			if (name == "Project inspection")
				title = "Inspected the project";
			if (name == "Compilation")
				title = "Checked compilation";
			if (name == "Game checks")
				title = "Checked gameplay and logs";
			if (name == "File edits" && !files.empty())
				title = std::format("Edited {} file{}", files.size(), files.size() == 1 ? "" : "s");
			if (name == "Screenshots")
			{
				title = "Inspected";
				std::set<std::string> seen;
				for (size_t i = first; i < end; ++i)
				{
					const nlohmann::json& args = steps[i].args;
					if (!args.contains("window") || !args.at("window").is_string())
						continue;
					std::string window = args.at("window").get<std::string>();
					if (seen.insert(window).second)
						title += (seen.size() == 1 ? " " : ", ") + window;
				}
			}
			if (name == "Research")
			{
				size_t agents = 0;
				for (const Ember::Research& child : turn.research)
				{
					if (child.step >= first && child.step < end)
						++agents;
				}
				if (agents)
					title = std::format("Delegated to {} subagent{}", agents, agents == 1 ? "" : "s");
				else
					title = "Assigned research";
			}
		}
		std::string counts;
		auto addCount = [&](size_t count, const char* label)
		{
			if (count == 0)
				return;
			if (!counts.empty())
				counts += ", ";
			counts += std::format("{} {}", count, label);
		};
		if (end - first > 1)
			addCount(end - first, "actions");
		addCount(passed, "passed");
		addCount(unverified, "unverified");
		addCount(failed, "failed");
		addCount(skipped, "skipped");
		if (!counts.empty())
			title += " (" + counts + ")";
		return title;
	}

	void DrawToolGroups(const Ember::Turn& turn)
	{
		if (!turn.toolGroups.empty())
		{
			std::string groups;
			for (const std::string& group : turn.toolGroups)
			{
				if (!groups.empty())
					groups += ", ";
				groups += group;
			}
			ImGui::TextWrapped("Tool groups: %s", groups.c_str());
		}
	}

	std::string IssueTitle(const Step& step)
	{
		const char* status = step.decision == "Denied" ? "Denied" : "Failed";
		return std::format("{}   {}", status, ActionName(step));
	}

	std::vector<size_t> UnresolvedIssues(const Ember::Turn& turn, size_t begin, size_t completed)
	{
		std::vector<size_t> issues;
		if (turn.archived && turn.archived->state == Ember::Checklist::Complete)
			return issues;

		const std::vector<Ember::Step>& steps = turn.plan.steps;
		for (size_t i = begin; i < completed; ++i)
		{
			const Ember::Step& step = steps[i];
			if (step.state != Step::Failed || step.ChecksGameplay())
				continue;
			const auto retry = [&](const Step& later)
			{
				if (later.state != Step::Done || step.action != later.action)
					return false;
				for (const char* key : {"path", "node", "object", "instance", "window", "id"})
				{
					if (step.args.contains(key) && (!later.args.contains(key) || step.args.at(key) != later.args.at(key)))
						return false;
				}
				return true;
			};
			if (!std::any_of(steps.begin() + i + 1, steps.end(), retry))
				issues.push_back(i);
		}
		return issues;
	}

	bool ShowActivityList(
		const Ember::Turn& turn, size_t begin, size_t completed, size_t updates, const std::vector<size_t>& issues, bool& toggled)
	{
		const std::vector<Ember::Step>& steps = turn.plan.steps;
		size_t last = completed;
		if (issues.empty() && !updates)
		{
			if (begin >= completed)
				return false;
			--last;
			const std::string_view category = GetCategory(steps[last]);
			while (last > begin && GetCategory(steps[last - 1]) == category)
			{
				--last;
			}
			if (last == begin)
				return true;
		}

		ImGui::PushID(int(begin));
		const bool expanded = ImGui::TreeNodeGetOpen(ImGui::GetID("activity"));
		std::string title = "Activity";
		if (!expanded)
		{
			if (!issues.empty())
				title = IssueTitle(steps[issues.back()]);
			else if (updates)
				title = std::format("Team activity ({} update{})", updates, updates == 1 ? "" : "s");
			else
				title = GroupTitle(turn, last, completed);
		}
		const ImVec4 color = !expanded && !issues.empty() ? EditorTheme::Warning : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		const bool open =
			ImGui::TreeNodeEx("activity", ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_NoTreePushOnOpen, "%s", title.c_str());
		ImGui::PopStyleColor();
		toggled |= ImGui::IsItemToggledOpen();
		ImGui::PopID();
		return open;
	}

	void DrawActivity(
		const Ember::Turn& turn, size_t begin, size_t limit, Ember::Verbosity view, const std::vector<size_t>& issues, bool busy, bool& toggled)
	{
		const Ember::Plan& plan = turn.plan;
		const std::vector<Ember::Step>& steps = plan.steps;
		if (begin == limit)
			return;
		if (view == Ember::Verbosity::Detailed)
		{
			for (size_t i = begin; i < limit; ++i)
			{
				DrawStep(turn, i, busy && i == plan.next, toggled);
			}
			return;
		}
		const size_t completed = std::min(limit, plan.next);
		if (begin >= completed)
			return;
		if (view == Ember::Verbosity::Compact)
		{
			size_t first = begin;
			while (first < completed)
			{
				const std::string_view category = GetCategory(steps[first]);
				size_t end = first + 1;
				while (end < completed && GetCategory(steps[end]) == category)
				{
					++end;
				}

				ImGui::PushID(int(first));
				ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
				const bool open = ImGui::TreeNodeEx("group", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", GroupTitle(turn, first, end).c_str());
				ImGui::PopStyleColor();
				toggled |= ImGui::IsItemToggledOpen();
				if (open)
				{
					DrawToolGroups(turn);
					for (size_t i = first; i < end; ++i)
					{
						DrawStep(turn, i, false, toggled);
					}
					ImGui::TreePop();
				}
				ImGui::PopID();
				first = end;
			}
		}
		if (view == Ember::Verbosity::Conversation)
		{
			for (size_t i = begin; i < completed; ++i)
			{
				if (steps[i].ChecksGameplay())
					DrawStep(turn, i, false, toggled);
			}
		}
		for (size_t i : issues)
		{
			if (i < begin || i >= completed)
				continue;
			const Ember::Step& step = steps[i];
			ImGui::PushID(int(i));
			ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Warning);
			bool open = ImGui::TreeNode("issue", "%s", IssueTitle(step).c_str());
			ImGui::PopStyleColor();
			toggled |= ImGui::IsItemToggledOpen();
			if (open)
			{
				ImGui::TextWrapped("%s", step.result.c_str());
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
	}
}

int WindowAIChat::Working() const
{
	const Ember::Conversation& chat = chatSession.Current();
	return chat.Busy() || (ai.IsEnabled() && chat.Waiting());
}

const Ember::Conversation* WindowAIChat::PendingRequest() const
{
	const Ember::Conversation& lead = chatSession.Current();
	if (lead.Waiting())
		return &lead;

	const Ember::Team* team = chatSession.ActiveTeam();
	if (!team || team->closed)
		return nullptr;
	for (const std::unique_ptr<Ember::Worker>& member : team->workers)
	{
		if (member->Active() && member->chat.Waiting())
			return &member->chat;
	}
	return nullptr;
}

void WindowAIChat::OpenNotification()
{
	const Ember::Conversation* pending = PendingRequest();
	const Ember::Team* team = chatSession.ActiveTeam();
	if (pending && pending->worker && team)
	{
		InspectWorker(*team, *pending->worker);
	}
	else
	{
		ShowLead();
		approvalName = "Ember";
	}
	noticeUntil = 0;
	notice.clear();
}

std::string WindowAIChat::LeadActivity() const
{
	const Ember::Conversation& chat = chatSession.Current();
	if (!chat.Busy() && !chat.Waiting() && !chat.task)
	{
		if (!chat.turns.empty() && !chat.turns.back().error.empty())
			return chat.turns.back().error;
		return "Finished";
	}
	return CurrentActivity(chat).label;
}

void WindowAIChat::Poll()
{
	Ember::Conversation& chat = chatSession.Current();
	const bool running = chat.Busy();
	chatSession.Sync();
	if (running && !chat.Busy() && !chat.Waiting() && !chat.task && !chat.turns.empty() && chat.turns.back().error.empty() &&
		ImGui::GetCurrentContext())
	{
		celebrationUntil = ImGui::GetTime() + 1.6;
	}
	UpdateMascots();
	if (!running || chat.Busy())
		return;
	if (chatSession.editor.cancelWork)
		chatSession.editor.cancelWork(chat.id);
	const bool focused = Focused() && !ImGui::GetIO().AppFocusLost;
	if (focused || chat.Waiting() || chat.task || chat.turns.empty() || !chat.turns.back().error.empty())
		return;
	notice = std::string("Ember finished  ") + chat.Label();
	noticeUntil = ImGui::GetTime() + 4;
}

WindowAIChat::WindowAIChat(ModuleAI& module, std::function<void()> openConfiguration)
	: ai(module), chatSession(module), configure(std::move(openConfiguration))
{
	name = Title;
	transcript.copyOnHover = true;
	composer.context.configure = configure;
	composer.attachButton = [this](float size)
	{
		browser.AttachButton(size);
	};
}

void WindowAIChat::Start()
{
	// Keep the editor's default font at index zero. These fonts are scoped to the chat.
	ImFontAtlas* atlas = ImGui::GetIO().Fonts;
	if (atlas->Fonts.empty())
		atlas->AddFontDefault();
	wchar_t windows[MAX_PATH]{};
	if (!GetWindowsDirectoryW(windows, MAX_PATH))
		return;
	auto load = [&](const char* name, bool merge = false)
	{
		const std::u8string path = (std::filesystem::path(windows) / "Fonts" / name).u8string();
		ImFontConfig config;
		config.MergeMode = merge;
		config.Flags |= ImFontFlags_NoLoadError;
		return atlas->AddFontFromFileTTF(reinterpret_cast<const char*>(path.c_str()), 16, &config);
	};
	chatFont = load("segoeui.ttf");
	if (chatFont)
		load("seguisym.ttf", true);
	transcript.codeFont = load("consola.ttf");
	if (transcript.codeFont)
		load("seguisym.ttf", true);
}

void WindowAIChat::DrawOptions()
{
	const Ember::Conversation& chat = chatSession.Current();
	if (!browser.visible)
	{
		if (ImGui::MenuItem("Find in conversation", "Ctrl+F"))
			focusFind = true;
		const bool canArchive =
			chatSession.vault.Enabled() && !Working() && !chat.task && chatSession.workingScene.empty() && chat.queuedMessage.empty();
		if (ImGui::MenuItem("Archive conversation...", nullptr, false, canArchive))
		{
			archiveRequested = true;
		}
		if (drawHistory)
			drawHistory(chat);
	}
	if (chatSession.vault.Enabled() && ImGui::MenuItem(browser.visible ? "Back to chat" : "Ember's Vault"))
	{
		browser.visible = !browser.visible;
	}
	ImGui::Separator();
	if (ImGui::BeginMenu("Conversation view"))
	{
		constexpr const char* names[] = {"Conversation", "Compact", "Detailed"};
		for (int i = 0; i < 3; ++i)
		{
			if (ImGui::MenuItem(names[i], nullptr, int(ai.GetVerbosity()) == i))
			{
				composer.error = ai.SetVerbosity(Ember::Verbosity(i));
			}
		}
		ImGui::EndMenu();
	}
	if (ImGui::MenuItem("Configure Ember"))
		configure();
}

void WindowAIChat::DrawArchiveConfirmation()
{
	if (archiveRequested)
	{
		archiveRequested = false;
		ImGui::OpenPopup("Archive conversation?");
	}
	if (ImGui::BeginPopupModal("Archive conversation?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::TextUnformatted("Save this conversation in the Vault and clear the chat?");
		ImGui::TextDisabled("All files, project changes and Undo history will be kept.");
		if (ImGui::Button("Archive") && chatSession.ArchiveConversation())
		{
			ShowLead();
			approvalName.clear();
			celebrationUntil = 0;
			notice.clear();
			scroll = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
			ImGui::CloseCurrentPopup();
		if (!chatSession.vault.error.empty())
			ImGui::TextWrapped("%s", chatSession.vault.error.c_str());
		ImGui::EndPopup();
	}
}

bool WindowAIChat::NeedsApproval(const Ember::Conversation& requester)
{
	if (requester.turns.empty())
		return false;
	const Ember::Plan& plan = requester.turns.back().plan;
	return plan.blocked || (requester.Busy() && plan.Pending() && plan.steps[plan.next].state == Step::Waiting);
}

void WindowAIChat::DrawApproval(float height, const std::vector<const Ember::Worker*>& pending)
{
	const Ember::Conversation& lead = chatSession.Current();
	auto owner = [](const Ember::Worker* member)
	{
		return member ? member->name : std::string("Ember");
	};
	std::vector<const Ember::Worker*>::const_iterator selected = std::ranges::find(pending, approvalName, owner);
	const Ember::Worker* worker = selected == pending.end() ? pending.front() : *selected;
	approvalName = owner(worker);
	auto label = [&](const Ember::Worker* member)
	{
		const Ember::Plan& request = (member ? member->chat : lead).turns.back().plan;
		const std::string action = request.blocked ? "Window access" : ActionName(request.steps.at(request.next));
		return owner(member) + "   " + action;
	};
	if (pending.size() > 1)
	{
		const std::string title = std::format("{} approvals   ·   {}", pending.size(), label(worker));
		ImGui::SetNextItemWidth(-1);
		if (ImGui::BeginCombo("##approvalQueue", title.c_str()))
		{
			for (const Ember::Worker* member : pending)
			{
				ImGui::PushID(owner(member).c_str());
				if (ImGui::Selectable(label(member).c_str(), member == worker))
				{
					worker = member;
					approvalName = owner(member);
				}
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		height = ImMax(1.f, height - ImGui::GetFrameHeightWithSpacing());
	}
	const Ember::Conversation& chat = worker ? worker->chat : lead;
	const Ember::Turn& turn = chat.turns.back();
	const Ember::Plan& plan = turn.plan;
	const bool blocked = plan.blocked != 0;
	const Ember::Step* step = !blocked && plan.Pending() && plan.steps[plan.next].state == Step::Waiting ? &plan.steps[plan.next] : nullptr;
	if (!blocked && !step)
		return;
	ImGui::PushID(chat.id);
	ImGui::PushID(int(chat.turns.size()));
	ImGui::PushID(int(plan.next));
	if (ImGui::BeginChild("##approval", {0, height}, ImGuiChildFlags_Borders))
	{
		const auto beside = [](const char* title)
		{
			if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + ImGui::CalcTextSize(title).x +
					2 * ImGui::GetStyle().FramePadding.x <
				ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
			{
				ImGui::SameLine();
			}
		};
		const bool replace = step && (step->action == "open_scene" || step->action == "new_scene") && sceneDirty && sceneDirty();
		const bool task = step && step->allowTask;
		const ImVec2 room = ImGui::GetContentRegionAvail();
		const float rows = room.x < (blocked ? 24.f : replace ? 21.f : task ? 18.f : 12.f) * ImGui::GetFontSize() ? 2.f : 1.f;
		const float details = ImMax(ImGui::GetTextLineHeightWithSpacing() * 2, room.y - rows * ImGui::GetFrameHeightWithSpacing());
		ImGui::BeginChild("##review", {0, details});
		const ImVec2 icon = ImGui::GetCursorScreenPos();
		const float side = ImGui::GetFontSize();
		ImGui::Dummy({side, side});
		if (worker)
			WorkerIcon(*chatSession.ActiveTeam(), *worker, icon, side);
		else
			leadMascot.Draw(icon, side, ai.skills.taskAnimations);
		ImGui::SameLine();
		ImGui::TextColored(EditorTheme::Warning, "%s   %s", approvalName.c_str(), blocked ? "Window access required" : "Approval required");
		if (worker)
			ImGui::TextWrapped("%s", worker->assignment.c_str());
		if (blocked)
			ImGui::TextWrapped("%s", turn.error.c_str());
		else
		{
			ImGui::TextWrapped("%s", step->approval.c_str());
			if (step->protection == "changes")
				ImGui::TextWrapped("Includes changes outside this task.");
			if (step->action == "build")
				ImGui::TextWrapped("%s", step->destination.c_str());
			for (const char* key : {"path", "node", "object", "window", "instance", "id", "source", "component"})
			{
				if (step->args.contains(key))
					ImGui::TextWrapped("%s   %s", key, step->args.at(key).dump().c_str());
			}
			if (turn.image)
				ImGui::TextWrapped("%s", step->args.dump(2).c_str());
			else if (step->action == "search_web")
			{
				ImGui::TextWrapped("Connection and public query\n%s", step->reviewDetails.c_str());
			}
			else if (step->action == "vault_inspect" && !step->reviewDetails.empty())
			{
				ImGui::TextWrapped("File and recipient\n%s", step->reviewDetails.c_str());
			}
			else if (!step->reviewDetails.empty())
			{
				if (ImGui::TreeNode("Affected scripts"))
				{
					ImGui::TextWrapped("%s", step->reviewDetails.c_str());
					ImGui::TreePop();
				}
			}
			else if (!step->args.empty() && ImGui::TreeNode("Details"))
			{
				ImGui::TextWrapped("%s", step->args.dump(2).c_str());
				ImGui::TreePop();
			}
		}
		ImGui::EndChild();
		if (blocked)
		{
			auto review = [&](bool allow, bool persist)
			{
				if (worker)
					chatSession.WorkerApproval(worker->name, allow, false, persist);
				else if (allow)
					chatSession.Grant(persist);
				else
					chatSession.Dismiss();
			};
			ImGui::BeginDisabled(chatSession.Unavailable() && !(turn.localCapture && ai.IsEnabled()));
			if (ImGui::Button("Allow once & retry"))
				review(true, false);
			beside("Always allow & retry");
			if (ImGui::Button("Always allow & retry"))
				review(true, true);
			ImGui::EndDisabled();
			beside("Dismiss");
			if (ImGui::Button("Dismiss"))
				review(false, false);
		}
		else
		{
			if (replace)
			{
				if (ImGui::Button("Save scene"))
					saveScene();
				beside("Discard and allow");
			}
			int choice = 0;
			if (ImGui::Button(replace ? "Discard and allow" : "Allow once"))
				choice = 1;
			if (task)
			{
				beside("Allow for task");
				if (ImGui::Button("Allow for task"))
					choice = 2;
				for (const Ember::ApprovalRule& rule : Ember::approvalRules)
				{
					if (step->rule == rule.key)
						ImGui::SetItemTooltip("For the rest of this task only\n%s", rule.label);
				}
			}
			beside("Reject");
			if (ImGui::Button("Reject"))
				choice = -1;
			if (choice && worker)
				chatSession.WorkerApproval(worker->name, choice > 0, choice == 2);
			else if (choice)
				chatSession.Approve(choice > 0, choice == 2);
		}
	}
	ImGui::EndChild();
	ImGui::PopID();
	ImGui::PopID();
	ImGui::PopID();
}

void WindowAIChat::DrawDocs(const Ember::Turn& turn, bool& toggled)
{
	if (!openDocs || !chatSession.manual || turn.messages.assistant.empty() || turn.docs.empty())
	{
		return;
	}

	const std::map<std::string, Docs::Page>& pages = chatSession.manual->pages;
	auto findPage = [&](const std::string& target)
	{
		return pages.find(target.substr(0, target.find('#')));
	};
	size_t count = 0;
	for (const std::string& target : turn.docs)
	{
		if (findPage(target) != pages.end())
		{
			++count;
		}
	}
	if (count == 0)
	{
		return;
	}

	const bool open = ImGui::TreeNodeEx("##docs", ImGuiTreeNodeFlags_SpanAvailWidth, "Docs (%zu)", count);
	toggled |= ImGui::IsItemToggledOpen();
	if (!open)
	{
		return;
	}

	for (const std::string& target : turn.docs)
	{
		std::map<std::string, Docs::Page>::const_iterator page = findPage(target);
		if (page == pages.end())
		{
			continue;
		}
		std::string title = "Docs / " + page->second.title;
		for (const Docs::Section& section : page->second.sections)
		{
			if (target == page->first + "#" + section.anchor)
			{
				title += " / " + section.heading;
				break;
			}
		}
		ImGui::PushID(target.c_str());
		if (ImGui::TextLink(title.c_str()))
		{
			openDocs(target);
		}
		ImGui::PopID();
	}
	ImGui::TreePop();
}

void WindowAIChat::DrawReply(const Ember::Conversation& chat, size_t turnIndex, int& messageIndex, bool& toggled, const Ember::Team* team)
{
	const Ember::Turn& turn = chat.turns[turnIndex];
	const Ember::Verbosity view = ai.GetVerbosity();
	const bool busy = turnIndex + 1 == chat.turns.size() && chat.Busy();
	if (chatSession.vault.Enabled())
	{
		const size_t owner = chat.worker ? inspectedTurn : turnIndex;
		transcript.save = [this, owner](std::string_view language, std::string_view text)
		{
			browser.Snippet(int(owner), std::string(language), std::string(text));
		};
	}
	if (view == Ember::Verbosity::Detailed)
		DrawToolGroups(turn);

	const std::vector<Ember::Step>& steps = turn.plan.steps;
	size_t first = 0;
	size_t eventIndex = 0;
	if (team)
	{
		const std::vector<Ember::TeamEvent>::const_iterator it = std::ranges::lower_bound(team->events, turnIndex, {}, &Ember::TeamEvent::turn);
		eventIndex = size_t(it - team->events.begin());
	}
	auto updates = [&](size_t end, size_t progressEnd)
	{
		size_t eventEnd = eventIndex;
		while (team && eventEnd < team->events.size())
		{
			const Ember::TeamEvent& event = team->events[eventEnd];
			if (event.turn != turnIndex || event.progressEnd >= progressEnd)
				break;
			++eventEnd;
		}

		const size_t completed = std::min(end, turn.plan.next);
		std::vector<size_t> issues;
		if (view != Ember::Verbosity::Detailed)
			issues = UnresolvedIssues(turn, first, completed);
		ImGui::PushID(chat.id);
		const bool show = view != Ember::Verbosity::Compact || ShowActivityList(turn, first, completed, eventEnd - eventIndex, issues, toggled);
		ImGui::PopID();
		auto activity = [&](size_t limit)
		{
			if (show)
			{
				ImGui::PushID(chat.id);
				DrawActivity(turn, first, limit, view, issues, busy, toggled);
				ImGui::PopID();
			}
			if (view != Ember::Verbosity::Conversation && !chat.recentCaptures.empty())
			{
				const Ember::Screenshot& shot = chat.recentCaptures.back();
				const std::span<const Step> batch(steps.begin() + first, steps.begin() + limit);
				if (shot.captureId && std::ranges::contains(batch, shot.captureId, &Step::captureId))
				{
					browser.CapturePreview(shot);
				}
			}
			first = limit;
		};
		if (!show)
			eventIndex = eventEnd;
		while (eventIndex < eventEnd)
		{
			const Ember::TeamEvent& event = team->events[eventIndex];
			activity(std::clamp(event.step, first, end));
			ImGui::PushID("teamEvent");
			ImGui::PushID(int(eventIndex));
			size_t last = eventIndex + 1;
			if (event.change && view != Ember::Verbosity::Detailed)
			{
				while (last < eventEnd)
				{
					const Ember::TeamEvent& next = team->events[last];
					if (!next.change || next.turn != event.turn || next.progressEnd != event.progressEnd || next.step != event.step ||
						next.name != event.name)
						break;
					++last;
				}
			}
			if (last == eventIndex + 1)
				DrawTeamEvent(*team, event, toggled);
			else
			{
				const bool expanded =
					ImGui::TreeNodeEx("edits", ImGuiTreeNodeFlags_SpanAvailWidth, "%s   %zu changes", event.name.c_str(), last - eventIndex);
				toggled |= ImGui::IsItemToggledOpen();
				if (expanded)
				{
					for (size_t i = eventIndex; i < last; ++i)
						ImGui::TextWrapped("%s", team->events[i].text.c_str());
					if (Ember::Worker* worker = team->Find(event.name); worker && ImGui::SmallButton("Inspect"))
						InspectWorker(*team, *worker);
					ImGui::TreePop();
				}
			}
			ImGui::PopID();
			ImGui::PopID();
			eventIndex = last;
		}
		activity(end);
	};
	size_t start = 0;
	for (const Ember::ActivityBreak& split : turn.activityBreaks)
	{
		updates(split.firstStep, split.progressEnd);
		transcript.Message(messageIndex++, false, turn.progress.substr(start, split.progressEnd - start));
		start = split.progressEnd + 2;
	}
	updates(steps.size(), std::string::npos);
	toggled |= Ember::Browser::DrawWebResearch(turn.web);
	if (turn.webLimitReached)
		ImGui::TextWrapped("Team web limit reached. Continuing with existing findings.");
	if (start < turn.progress.size())
	{
		std::string text = turn.progress.substr(start);
		if (!turn.messages.assistant.empty())
			text += "\n\n" + turn.messages.assistant;
		transcript.Message(messageIndex++, false, text, &turn);
	}
	else
	{
		transcript.Message(messageIndex++, false, turn.messages.assistant, &turn);
	}
}

void WindowAIChat::DrawFind(int owner)
{
	EmberTranscript::Find& find = transcript.find;
	if (findOwner != owner || (findOpen && showChanges))
	{
		findOwner = owner;
		findOpen = false;
		findQuery.clear();
		find = {};
	}
	const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
		!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && !ImGui::GetDragDropPayload();
	if (focused && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F))
		focusFind = true;
	if (focusFind)
	{
		findOpen = true;
		showChanges = false;
		focus = false;
		ImGui::SetKeyboardFocusHere();
		focusFind = false;
	}
	if (!findOpen)
		return;

	const float side = ImGui::GetFrameHeight();
	const float gap = ImGui::GetStyle().ItemSpacing.x;
	std::string count;
	if (find.count)
		count = std::format("{} / {}", find.current + 1, find.count);
	else if (!find.term.empty())
		count = "No matches";
	const float width = ImMax(ImGui::CalcTextSize("No matches").x, ImGui::CalcTextSize(count.c_str()).x);
	ImGui::SetNextItemWidth(ImMax(1.f, ImGui::GetContentRegionAvail().x - width - 3 * side - 4 * gap));
	const bool enter = ImGui::InputTextWithHint(
		"##FindMessages", "Find in chat", &findQuery, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	if (ImGui::IsItemEdited())
	{
		find = {.term = Docs::Fold(findQuery), .reveal = true};
		scroll = false;
	}
	if (enter)
		ImGui::SetKeyboardFocusHere(-1);
	ImGui::SetItemTooltip("Search messages in this conversation locally. Nothing is sent to Ember.");
	ImGui::SameLine();
	const float x = ImGui::GetCursorPosX();
	ImGui::AlignTextToFramePadding();
	ImGui::TextDisabled("%s", count.c_str());
	ImGui::SameLine(x + width + gap);
	ImGui::BeginDisabled(!find.count);
	const bool previous = ImGui::ArrowButton("##PreviousMatch", ImGuiDir_Up);
	ImGui::SetItemTooltip("Previous match (Shift+Enter)");
	ImGui::SameLine();
	const bool next = ImGui::ArrowButton("##NextMatch", ImGuiDir_Down);
	ImGui::SetItemTooltip("Next match (Enter)");
	ImGui::EndDisabled();
	if (find.count && (enter || previous || next))
	{
		const bool back = previous || (enter && ImGui::GetIO().KeyShift);
		find.current = (find.current + (back ? find.count - 1 : 1)) % find.count;
		find.reveal = true;
		scroll = false;
	}
	ImGui::SameLine();
	if (ImGui::Button("x##CloseFind", {side, side}))
		CloseFind();
	ImGui::SetItemTooltip("Close search (Esc)");
}

void WindowAIChat::CloseFind()
{
	findOpen = false;
	findQuery.clear();
	transcript.find = {};
	focus = !composer.Writing();
}

void WindowAIChat::DrawConversation()
{
	Ember::Conversation& chat = chatSession.Current();
	const char* problem = chatSession.Unavailable();
	Ember::Team* team = chatSession.ActiveTeam();
	const Ember::Team* viewed = inspectedTurn < chat.turns.size() ? chat.turns[inspectedTurn].team.get() : nullptr;
	const Ember::Worker* member = viewed ? viewed->Find(inspectedWorker) : nullptr;
	if (member && !inspectingHistory && (viewed->closed || member->status == "Closed"))
	{
		ShowLead();
		member = nullptr;
	}
	DrawFind(member ? member->chat.id : chat.id);
	const float em = ImGui::GetFontSize();
	const float gap = ImGui::GetStyle().ItemSpacing.y;
	const ImVec2 room = ImGui::GetContentRegionAvail();
	const float height = composer.Height(chat.draft, room.x, room.y * .45f);
	const bool showControls = chatSession.vault.Enabled() && browser.HasControls();
	const float bar = showControls ? ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ScrollbarSize + gap : 0.f;
	const float available = room.y - height - gap - bar;
	std::vector<const Ember::Worker*> members, approvals;
	if (NeedsApproval(chat))
		approvals.push_back(nullptr);
	if (team && !team->closed)
	{
		for (const std::unique_ptr<Ember::Worker>& worker : team->workers)
		{
			if (worker->status == "Closed")
				continue;
			members.push_back(worker.get());
			if (worker->Active() && NeedsApproval(worker->chat))
				approvals.push_back(worker.get());
		}
	}
	const bool needsApproval = !approvals.empty();
	const bool showActivity = chat.Busy() && !needsApproval;
	const float cardHeight = needsApproval ? ImClamp(available * .55f, em * (approvals.size() > 1 ? 7 : 5), em * 11) : 0;
	const float space = available - (needsApproval ? cardHeight + gap : showActivity ? em + gap : 0);
	const float row = ImGui::GetFrameHeightWithSpacing();
	const bool hasTeam = !member && !members.empty();
	float teamHeight = 0;
	if (hasTeam && space >= row * (chat.task ? 4 : 3))
	{
		const float rows = teamCollapsed ? 1.f : ImMin(5.f, float(members.size()) + 2);
		teamHeight = ImMin(rows * row, space * .36f);
	}
	const float remaining = space - teamHeight - (teamHeight ? gap : 0);
	const float taskHeight = member ? 0 : ChecklistHeight(chat, remaining);
	const float pageHeight = ImMax(1.f, remaining - taskHeight - (taskHeight ? gap : 0));
	ImGui::PushID(chat.id);
	EmberTranscript::Selection selection;
	if (member)
		DrawWorker(*viewed, *member, pageHeight);
	else if (ImGui::BeginChild("Transcript", {0, pageHeight}))
	{
		if (!chatSession.vault.Enabled() && !chatSession.vault.error.empty())
			ImGui::TextWrapped("%s", chatSession.vault.error.c_str());
		if (!ai.skills.projectError.empty())
			ImGui::TextWrapped("%s", ai.skills.projectError.c_str());
		if (!ai.skills.agents.empty() && !ai.skills.projectTrusted)
		{
			ImGui::TextWrapped("AGENTS.md has new instructions for every chat in this project.");
			if (ImGui::TreeNode("Review project instructions"))
			{
				ImGui::TextWrapped("%s", ai.skills.agents.c_str());
				if (ImGui::Button("Trust this version"))
				{
					std::string reviewed = ai.skills.agents;
					try
					{
						ai.skills.TrustProject(reviewed);
					}
					catch (const std::exception& e)
					{
						composer.error = e.what();
					}
				}
				ImGui::TreePop();
			}
		}
		const ImVec2 top = ImGui::GetCursorScreenPos();
		const bool atBottom = ImGui::GetScrollMaxY() - ImGui::GetScrollY() <= 2.f;
		const float width = ImGui::GetContentRegionAvail().x;
		const auto center = [&](float w)
		{
			ImGui::SetCursorPosX(ImMax(0.f, (width - w) * .5f));
		};
		if (chat.turns.empty())
		{
			ImGui::SetCursorPosY(ImMax(0.f, (pageHeight - em * (problem ? 9 : 5)) * .45f));
			if (ImTextureID icon = ImGui::GetLabelIcon(Title))
			{
				center(em * 2);
				ImGui::ImageWithBg(icon, {em * 2, em * 2}, {0, 0}, {1, 1}, {}, ImGui::GetStyleColorVec4(ImGuiCol_TextLink));
			}
			const char* text = problem ? "Set up Ember" : "What can I help with?";
			ImGui::PushFont(nullptr, em * 1.25f);
			center(ImGui::CalcTextSize(text).x);
			ImGui::TextWrapped("%s", text);
			ImGui::PopFont();
		}
		transcript.Begin();
		bool toggled = false;
		int index = 0;
		const Ember::Team* history = nullptr;
		for (size_t turnIndex = 0; turnIndex < chat.turns.size(); ++turnIndex)
		{
			Ember::Turn& turn = chat.turns[turnIndex];
			transcript.Message(index++, true, turn.messages.user);
			const bool latest = &turn == &chat.turns.back();
			const Ember::Plan& plan = turn.plan;
			ImGui::PushID(index);
			browser.Cards(turn.attached);
			if (!turn.effortWarning.empty())
			{
				ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Warning);
				ImGui::TextWrapped("%s", turn.effortWarning.c_str());
				ImGui::PopStyleColor();
			}
			if (!turn.skillWarning.empty())
				ImGui::TextWrapped("%s", turn.skillWarning.c_str());
			for (std::map<std::string, std::pair<std::string, std::string>>::iterator it = turn.skills.begin(); it != turn.skills.end();)
			{
				std::pair<const std::string, std::pair<std::string, std::string>>& namePair = *it;
				const std::string& name = namePair.first;
				std::pair<std::string, std::string>& pin = namePair.second;
				ImGui::PushID(name.c_str());
				bool show = ImGui::TreeNode("skill", "$%s   %s", name.c_str(), pin.second.c_str());
				ImGui::SetItemTooltip("Activated via %s. View instructions.", pin.second.c_str());
				if (show)
				{
					try
					{
						ImGui::TextWrapped("%s", ai.skills.Pinned(name, pin.first).Instructions().c_str());
					}
					catch (...)
					{
						ImGui::TextDisabled("This version is unavailable.");
					}
					ImGui::TreePop();
				}
				bool remove = false;
				if (latest && chat.task && !chat.Busy())
				{
					if (!show)
						ImGui::SameLine();
					remove = ImGui::SmallButton("Remove");
				}
				ImGui::PopID();
				if (remove)
				{
					turn.excluded.insert(name);
					it = turn.skills.erase(it);
				}
				else
					++it;
			}
			if (turn.team)
				history = turn.team.get();
			DrawReply(chat, turnIndex, index, toggled, history);
			DrawDocs(turn, toggled);
			if (turn.archived)
			{
				history = nullptr;
				Ember::Checklist& task = *turn.archived;
				bool open = ImGui::TreeNodeEx("##archive", ImGuiTreeNodeFlags_SpanAvailWidth, "%s   %zu/%zu   %s",
					task.state == Ember::Checklist::Complete ? "Completed" : "Cancelled", task.Done(), task.items.size(), task.title.c_str());
				ImGui::TextDisabled("%s", task.GetTotals().c_str());
				if (open)
				{
					Objectives(task);
					ImGui::TreePop();
				}
			}
			ImGui::PushID("generated");
			browser.Cards(turn.generated);
			ImGui::PopID();
			if (!turn.error.empty() && !(latest && plan.blocked))
			{
				ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Warning);
				ImGui::TextWrapped("%s", turn.error.c_str());
				ImGui::PopStyleColor();
				if (!problem && latest && !chat.task && !turn.archived && (turn.interrupted || turn.image))
				{
					if (ImGui::Button("Retry"))
						browser.Retry();
				}
				else if (!problem && latest && !chat.task && !plan.dismissed && plan.steps.empty() && ImGui::Button("Retry"))
				{
					if (chatSession.Send(true))
						scroll = true;
				}
			}
			ImGui::PopID();
		}
		selection = transcript.End();
		if (hasTeam && !teamHeight)
			DrawTeam(*team, members, row * (teamCollapsed ? 1.f : 4.f));
		if (problem)
		{
			if (chat.turns.empty())
				center(ImGui::CalcTextSize(problem).x);
			ImGui::TextWrapped("%s", problem);
			if (chat.turns.empty())
			{
				ImGui::Spacing();
				center(ImGui::CalcTextSize("Configure Ember").x + 2 * ImGui::GetStyle().FramePadding.x);
			}
			if (ImGui::Button("Configure Ember"))
				configure();
		}
		if (!composer.error.empty())
		{
			ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Error);
			ImGui::TextWrapped("%s", composer.error.c_str());
			ImGui::PopStyleColor();
		}
		ImGui::Dummy({1, em * .3f});
		if (scroll || (atBottom && !toggled && transcript.find.term.empty()))
		{
			ImGui::SetScrollHereY(1.f);
			scroll = false;
		}
		else if (!atBottom)
		{
			const float size = ImGui::GetFrameHeight();
			ImGui::SetCursorScreenPos(top + ImVec2((room.x - size) / 2, ImGui::GetScrollY() + pageHeight - size - gap));
			if (JumpToLatestButton())
				scroll = true;
		}
	}
	if (!member)
		ImGui::EndChild();
	if (selection.action != EmberTranscript::Action::None)
	{
		chatSession.Quote(selection.text);
		focus = true;
	}
	{
		if (showActivity && chat.Busy())
		{
			DrawLiveActivity(chat, leadMascot, ai.skills.taskAnimations, room.x, em);
		}
		if (teamHeight)
			DrawTeam(*team, members, teamHeight);
		if (chat.task && taskHeight)
			DrawChecklist(chatSession, taskHeight, ai.RequestLimit());
		if (needsApproval)
		{
			std::erase_if(approvals, [&](const Ember::Worker* worker)
			{
				return !NeedsApproval(worker ? worker->chat : chat);
			});
			if (!approvals.empty())
				DrawApproval(cardHeight, approvals);
		}
		if (showControls)
		{
			browser.Controls();
		}
		// A quote or send may request input focus one frame before the composer draws.
		// Respect a newer choice of panel in the meantime.
		const bool focusDraft = std::exchange(focus, false) && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		const EmberComposer::Action action =
			composer.Draw(ai, chat, height, !problem || chatSession.CanCaptureLocally(), focusDraft, &chatSession);
		if (action == EmberComposer::Action::Send && SendDraft())
			focus = scroll = true;
		if (action == EmberComposer::Action::Stop)
			chatSession.Stop();
	}
	ImGui::PopID();
}

void WindowAIChat::DrawChat()
{
	if (!chatSession.editor.execute)
	{
		chatSession.Sync();
		UpdateMascots();
	}
	browser.Begin();
	const float em = ImGui::GetFontSize();
	const float width = ImGui::GetContentRegionAvail().x;
	const float inset = ImClamp(width * .045f, em * .5f, em * 2.5f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(inset, em * .7f));
	if (ImGui::BeginChild(
			"Chat", {}, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
	{
		ImGui::PopStyleVar();
		DrawArchiveConfirmation();
		if (!chatSession.workingScene.empty())
		{
			if (Working() || chatSession.Current().task)
				ImGui::TextDisabled("Working in %s", chatSession.workingScene.c_str());
			else
				ImGui::TextWrapped("Unsaved work in %s. Reopen that scene to review and save it.", chatSession.workingScene.c_str());
		}
		Ember::Conversation& current = chatSession.Current();
		if (!current.queuedMessage.empty())
		{
			ImGui::TextDisabled("Queued for %s", current.queuedScene.empty() ? "untitled scene" : current.queuedScene.c_str());
			if (ImGui::SmallButton("Return queued message to draft"))
			{
				current.draft = std::exchange(current.queuedMessage, {}) + "\n" + current.draft;
				current.queuedObject.clear();
				current.attached.insert(current.attached.end(), current.queuedAttachments.begin(), current.queuedAttachments.end());
				current.queuedAttachments.clear();
			}
		}
		if (browser.visible)
			browser.Draw(transcript.codeFont);
		else
			DrawConversation();
	}
	else
		ImGui::PopStyleVar();
	ImGui::EndChild();
	browser.Finish();
}

void WindowAIChat::Connect(Ember::Executor editor)
{
	chatSession.editor = std::move(editor);
	chatSession.OpenVault(std::filesystem::current_path());
}

void WindowAIChat::Shutdown()
{
	if (chatSession.editor.cancelWork)
		chatSession.editor.cancelWork(0);
	chatSession.SaveVault();
	browser.Clear();
}

void WindowAIChat::Update()
{
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	const bool visible = EditorDrawer::Begin(*this);
	ImGui::PopStyleVar();
	if (visible)
	{
		const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
		if (clicked && !ImGui::GetTopMostPopupModal() &&
			!ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
		{
			focus = false;
			if (composer.Writing())
				ImGui::ClearActiveID();
		}
		TrackTyping();
		DrawHeader();
		if (chatFont)
			ImGui::PushFont(chatFont, 16.f);
		DrawChat();
		if (chatFont)
			ImGui::PopFont();
	}
	ImGui::End();
	keepFocus = false;
}

#pragma region Drawer

void WindowAIChat::LoadSettings(const pugi::xml_node& settings)
{
	const float width = settings.attribute("drawerWidth").as_float();
	drawerWidth = std::isfinite(width) && width > 0 && width < 1 ? width : 0;
}

void WindowAIChat::SaveSettings(pugi::xml_node settings) const
{
	if (!settings.attribute("drawerWidth"))
		settings.append_attribute("drawerWidth");
	settings.attribute("drawerWidth") = drawerWidth;
}

float WindowAIChat::DrawerWidth() const
{
	const float editor = ImGui::GetMainViewport()->Size.x;
	const float maximum = std::round(editor * .6f);
	const float minimum = std::min(340.f, maximum);
	const float width = drawerWidth > 0 ? editor * drawerWidth : std::min(editor * .27f, 510.f);
	return std::clamp(std::round(width), minimum, maximum);
}

float WindowAIChat::VisibleWidth() const
{
	return std::ceil(drawer.visible * DrawerWidth());
}

float WindowAIChat::ReservedWidth() const
{
	return enabled ? DrawerWidth() : VisibleWidth();
}

void WindowAIChat::SlideDrawer()
{
	const ImGuiViewport& viewport = *ImGui::GetMainViewport();
	if (hidden || viewport.Size.x < 1 || viewport.Size.y < 1)
	{
		ResetSlide();
		return;
	}
	drawer.Slide(enabled ? 1.f : 0.f);
}

void WindowAIChat::ResetSlide()
{
	drawer.Reset();
}

void WindowAIChat::DrawDrawer()
{
	const float visible = VisibleWidth();
	if (visible <= 0)
		return;

	// Slide the full-sized chat under the right edge so its text never wraps again on the way.
	// The main menu covers the top of the editor, so the header starts below it.
	ImGuiViewportP* viewport = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport());
	const ImRect area = viewport->GetBuildWorkRect();
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowPos({area.Max.x - visible, area.Min.y});
	ImGui::SetNextWindowSize({DrawerWidth(), area.GetHeight()});
	if (drawer.opening && !keepFocus)
	{
		ImGui::SetNextWindowFocus();
		focus = true;
	}
	Update();
}

void WindowAIChat::DrawHeader()
{
	ImRect room = EditorDrawer::DrawHeader(Title);
	if (drawer.visible == 1 && enabled && EditorDrawer::DragEdge(ImGuiDir_Left))
	{
		const ImGuiViewport& viewport = *ImGui::GetMainViewport();
		const float right = viewport.Pos.x + viewport.Size.x;
		drawerWidth = std::clamp((right - ImGui::GetMousePos().x) / viewport.Size.x, .01f, .6f);
		// Remember the width that fits, not how far the mouse went past it.
		drawerWidth = DrawerWidth() / viewport.Size.x;
	}
	if (EditorDrawer::OptionsButton(room))
		ImGui::OpenPopup("##ChatOptions");
	if (ImGui::BeginPopup("##ChatOptions"))
	{
		DrawOptions();
		ImGui::EndPopup();
	}
	if (room.GetWidth() > 0)
	{
		ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), room.Min, room.Max, room.Max.x, Title, nullptr, nullptr);
	}
	ImGui::SetCursorScreenPos(ImGui::GetWindowPos() + ImVec2(EditorDrawer::Grip, EditorDrawer::HeaderHeight()));
}

bool WindowAIChat::Focused() const
{
	const ImGuiWindow* focused = ImGui::GetCurrentContext()->NavWindow;
	return enabled && focused && focused->RootWindow == ImGui::FindWindowByName(Title);
}

void WindowAIChat::TrackTyping()
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	const bool typed = context.LastKeyboardKeyPressTime == context.Time || !context.IO.InputQueueCharacters.empty();
	if (typed || !composer.Writing())
		typedAt = context.IO.MousePos;
}

bool WindowAIChat::YieldsSpace() const
{
	const float nudge = ImGui::GetFontSize();
	return composer.Writing() && ImLengthSqr(ImGui::GetIO().MousePos - typedAt) > nudge * nudge;
}

void WindowAIChat::StepBack()
{
	// The message box closes its own suggestions.
	if (composer.Suggesting())
		return;

	if (findOpen && !browser.visible)
	{
		CloseFind();
	}
	else if (ImGui::IsAnyItemActive())
	{
		// Hide the navigation cursor, or Space would enter the text box again.
		ImGui::ClearActiveID();
		ImGui::SetNavCursorVisible(false);
	}
	else if (browser.visible)
	{
		browser.visible = false;
		focus = false;
	}
	else if (!inspectedWorker.empty())
	{
		ShowLead();
		focus = false;
	}
	else
	{
		enabled = false;
	}
	// A text box discards its changes when it sees Escape. Keep the key away from it.
	ImGui::SetKeyOwner(ImGuiKey_Escape, ImHashStr(Title), ImGuiInputFlags_LockThisFrame);
}

#pragma endregion

Ember::Vault& WindowAIChat::Vault()
{
	return chatSession.vault;
}

bool WindowAIChat::Drop(const char* path, float x, float y)
{
	return enabled && browser.Drop(path, x, y);
}

const char* WindowAIChat::SettingsKey() const
{
	return "Ember";
}
