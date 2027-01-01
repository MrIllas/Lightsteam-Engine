#define IMGUI_DEFINE_MATH_OPERATORS
#include "EditorStatusBar.h"
#include "BackgroundJobManager.h"
#include "EditorTheme.h"
#include "Tools/ImGuiUtilities.h"
#include "SceneToolbar.h"

namespace
{
	using Status = BackgroundJobStatus;

	constexpr const char* barName = "##StatusBar";
	constexpr const char* listName = "##BackgroundTasks";

	// Both windows stay above the Scene and the Game, and below every tool.
	constexpr ImGuiWindowFlags overlayFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing |
		ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;

	bool Active(Status status)
	{
		return status == Status::Running || status == Status::Cancelling;
	}

	void DrawRing(ImDrawList* draw, ImVec2 center, float radius, const BackgroundJobInfo* job)
	{
		const float stroke = ImMax(1.5f, radius * .3f);
		const ImU32 track = ImGui::GetColorU32(ImGuiCol_Text, job ? .22f : .76f);
		draw->AddCircle(center, radius, track, 24, stroke);
		if (!job)
		{
			draw->AddLine(center, center - ImVec2(0, radius * .6f), track, stroke);
			draw->AddLine(center, center + ImVec2(radius * .46f, radius * .22f), track, stroke);
			return;
		}
		if (!Active(job->status))
		{
			const ImU32 color = job->status == Status::Failed ? ImGui::GetColorU32(EditorTheme::Error)
				: job->status == Status::Completed			  ? ImGui::GetColorU32(EditorTheme::Success)
															  : ImGui::GetColorU32(ImGuiCol_TextDisabled);
			draw->AddCircleFilled(center, radius * .62f, color);
			return;
		}
		const float angle = job->total ? -IM_PI * .5f : float(ImGui::GetTime() * 4);
		const float progress = job->total ? ImClamp(float(job->done) / job->total, .03f, 1.f) : .32f;
		draw->PathArcTo(center, radius, angle, angle + 2 * IM_PI * progress, 32);
		draw->PathStroke(ImGui::GetColorU32(ImGuiCol_PlotHistogram), 0, stroke);
	}

	void DrawJob(const BackgroundJobInfo& job, ImVec2 pos, float width, float height, bool details)
	{
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const float em = ImGui::GetFontSize();
		DrawRing(draw, pos + ImVec2(em, height * .5f), em * .42f, &job);
		char percentage[16];
		if (job.total)
			ImFormatString(percentage, sizeof(percentage), "%.4g%%", ImMin(100., 100. * job.done / job.total));
		if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(pos, pos + ImVec2(width, height)))
		{
			if (job.total)
				ImGui::SetTooltip("%s (%llu/%llu)", percentage, job.done, job.total);
			else if (job.done)
				ImGui::SetTooltip("%llu/?", job.done);
		}
		if (width < 7 * em)
			return;
		const int seconds = int(job.elapsed.count() / 1000);
		char elapsed[32];
		if (seconds >= 3600)
			ImFormatString(elapsed, sizeof(elapsed), "%dh %02dm", seconds / 3600, seconds / 60 % 60);
		else if (seconds >= 60)
			ImFormatString(elapsed, sizeof(elapsed), "%dm %02ds", seconds / 60, seconds % 60);
		else
			ImFormatString(elapsed, sizeof(elapsed), "%ds", seconds);
		const float y = pos.y + (height - em) * .5f;
		float right = pos.x + width - em * .75f;
		const ImU32 muted = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		const auto detail = [&](const char* text, ImU32 color)
		{
			right -= ImGui::CalcTextSize(text).x;
			draw->AddText({right, y}, color, text);
			right -= em;
		};
		detail(elapsed, muted);
		if (details && width >= 19 * em)
		{
			switch (job.status)
			{
				case Status::Completed:
					detail("Done", muted);
					break;
				case Status::Cancelled:
					detail("Cancelled", muted);
					break;
				case Status::Cancelling:
					detail("Stopping", muted);
					break;
				case Status::Failed:
					detail("Failed", ImGui::GetColorU32(EditorTheme::Error));
					break;
				case Status::Running:
					if (job.total)
						detail(percentage, ImGui::GetColorU32(ImGuiCol_PlotHistogram));
					else
						detail("Running", muted);
					break;
			}
		}
		const float left = pos.x + em * 2;
		if (right > left)
			ImGui::RenderTextEllipsis(draw, {left, y}, {right, pos.y + height}, right, job.name.c_str(), nullptr, nullptr);
	}
}

float EditorStatusBar::Height()
{
	// 19 pixels at the default font size. Unreal Engine's bar has 29.
	return ImTrunc(ImGui::GetFontSize() * 1.5f);
}

EditorStatusBar::Action EditorStatusBar::Draw(bool libraryOpen, bool consoleOpen)
{
	const float height = Height();
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
	const bool visible = ImGui::BeginViewportSideBar(barName, ImGui::GetMainViewport(), ImGuiDir_Down, height, overlayFlags);
	ImGui::PopStyleColor();
	ImGui::PopStyleVar(2);

	Action action = Action::None;
	if (visible)
	{
		float used = 0;
		float width = 0;
		if (DrawButton("Library", libraryOpen, used, width))
			action = Action::Library;
		used += width;
		if (DrawButton("Console", consoleOpen, used, width))
			action = Action::Console;
		used += width;
		DrawTasks(ImGui::GetWindowWidth() - used);
		const ImVec2 pos = ImGui::GetWindowPos();
		ImGui::GetWindowDrawList()->AddRectFilled(pos, pos + ImVec2(ImGui::GetWindowWidth(), 1), ImGui::GetColorU32(ImGuiCol_Border));
	}
	ImGui::End();
	return action;
}

bool EditorStatusBar::DrawButton(const char* label, bool open, float x, float& width)
{
	const float em = ImGui::GetFontSize();
	const float height = ImGui::GetWindowHeight();
	const float padding = em * .75f;
	const float gap = em * .45f;
	const ImVec2 pos = ImGui::GetWindowPos();
	const ImVec2 size(2 * padding + em + gap + ImGui::CalcTextSize(label).x, height);
	width = size.x;

	ImGui::SetCursorPos({x, 0});
	const bool clicked = ImGui::InvisibleButton(label, size);
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImVec2 buttonPos = pos + ImVec2(x, 0);
	if (ImGui::IsItemHovered())
	{
		draw->AddRectFilled(buttonPos, buttonPos + size, ImGui::GetColorU32(ImGuiCol_ButtonHovered, .6f));
		ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	}
	const ImU32 tint = ImGui::GetColorU32(open ? ImGuiCol_TextLink : ImGuiCol_Text);
	const ImVec2 icon = buttonPos + ImVec2(padding, ImTrunc((height - em) * .5f) + 1);
	if (const ImTextureID texture = ImGui::GetLabelIcon(label))
	{
		draw->AddImage(texture, icon, icon + ImVec2(em, em), {0, 0}, {1, 1}, tint);
	}
	draw->AddText(icon + ImVec2(em + gap, 0), tint, label);
	draw->AddRectFilled(buttonPos + ImVec2(size.x, 0), buttonPos + ImVec2(size.x + 1, height), ImGui::GetColorU32(ImGuiCol_Border));
	return clicked;
}

void EditorStatusBar::DrawTasks(float room)
{
	const float em = ImGui::GetFontSize();
	const float height = ImGui::GetWindowHeight();
	const std::vector<BackgroundJobInfo> jobs = BackgroundJobManager::Instance().Snapshot(false);
	const int count = int(jobs.size());
	const float jobWidth = 17 * em;
	const int visible = ImMin(count, ImClamp(int(room / jobWidth), 1, 3));
	const float more = count > visible ? 3 * em : 0;
	const float width = count ? ImMin(visible * jobWidth + more, room) : 2.5f * em;
	tasksHovered = false;
	if (width > room || width <= more)
		return;

	const ImVec2 box(width, height);
	ImGui::SetCursorPos({ImGui::GetWindowWidth() - width, 0});
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	if (ImGui::InvisibleButton("Show tasks", box))
		tasksOpen = !tasksOpen;
	tasksHovered = ImGui::IsItemHovered();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	if (tasksHovered)
	{
		draw->AddRectFilled(pos, pos + box, ImGui::GetColorU32(ImGuiCol_ButtonHovered, .6f));
		ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		if (!count)
			ImGui::SetItemTooltip("Background Tasks");
	}
	draw->AddRectFilled(pos, pos + ImVec2(1, height), ImGui::GetColorU32(ImGuiCol_Border));
	if (!count)
		DrawRing(draw, pos + box * .5f, em * .42f, nullptr);
	const float span = ImMin(jobWidth, width - more);
	for (int i = 0; i < visible; ++i)
	{
		// Start below the border line, like the Library label.
		DrawJob(jobs[i], pos + ImVec2(span * i, 1), span, height, false);
	}
	if (more > 0)
	{
		const std::string hidden = "+" + std::to_string(count - visible);
		draw->AddText(pos + ImVec2(width - more, (height - em) * .5f + 1), ImGui::GetColorU32(ImGuiCol_Text), hidden.c_str());
	}
}

float EditorStatusBar::DrawTaskList(const ImRect& view)
{
	if (!tasksOpen)
		return 0;
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float em = ImGui::GetFontSize();
	const float row = ImGui::GetFrameHeight() + 4;
	const float margin = 8;
	const ImVec2 room = view.GetSize();
	const float available = room.y - SceneToolbar::Height() - 2 * margin;
	if (available < 2 * row || room.x < 14 * em)
		return 0;

	BackgroundJobManager& manager = BackgroundJobManager::Instance();
	const std::vector<BackgroundJobInfo> jobs = manager.Snapshot();
	const float width = ImMin(26 * em, room.x - 2 * margin);
	const float height = ImMin(row * (1 + ImClamp(int(jobs.size()), 1, 8)) + 4, available * .5f + row);
	const ImVec2 box(width, height);
	const ImVec2 pos = view.Max - box - ImVec2(margin, margin);
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(box);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	const bool visible = ImGui::Begin(listName, nullptr, overlayFlags | ImGuiWindowFlags_NoBackground);
	ImGui::PopStyleVar();
	if (visible)
	{
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImU32 tint = ImGui::GetColorU32(ImGuiCol_Text);
		const ImU32 edge = ImGui::GetColorU32(ImGuiCol_Text, .18f);
		const float radius = em * .55f;
		draw->AddRectFilled(pos, pos + box, ImGui::GetColorU32(ImGuiCol_WindowBg, .96f), radius);
		draw->AddRect(pos, pos + box, edge, radius);

		const char* clear = width > 21 * em ? "Clear inactive" : "Clear";
		const float button = ImGui::CalcTextSize(clear).x + 2 * ImGui::GetStyle().FramePadding.x;
		const float title = width - button - em;
		ImGui::SetCursorPos({0, 0});
		if (ImGui::InvisibleButton("Collapse tasks", {title, row}))
			tasksOpen = false;
		if (ImGui::IsItemHovered())
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		ImGui::RenderArrow(draw, pos + ImVec2(em * .65f, row * .5f - em * .4f), tint, ImGuiDir_Down, .8f);
		ImGui::RenderTextEllipsis(
			draw, pos + ImVec2(2 * em, (row - em) * .5f), pos + ImVec2(title, row), pos.x + title, "Background Tasks", nullptr, nullptr);
		ImGui::SetCursorPos({width - button - .5f * em, 2});
		ImGui::BeginDisabled(jobs.empty() || Active(jobs.back().status));
		if (ImGui::Button(clear))
			manager.ClearInactive();
		ImGui::EndDisabled();
		draw->AddLine(pos + ImVec2(1, row), pos + ImVec2(width - 1, row), edge);

		ImGui::SetCursorPos({1, row + 1});
		if (ImGui::BeginChild("Jobs", {width - 2, height - row - 2}))
		{
			if (jobs.empty())
			{
				ImGui::SetCursorPos({em, (row - em) * .5f});
				ImGui::TextDisabled("No background tasks");
			}
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
			for (const BackgroundJobInfo& job : jobs)
			{
				const float span = ImGui::GetContentRegionAvail().x;
				DrawJob(job, ImGui::GetCursorScreenPos(), span, row, true);
				ImGui::Dummy({span, row});
			}
			ImGui::PopStyleVar();
		}
		ImGui::EndChild();
	}
	ImGui::End();
	return height + margin;
}

bool EditorStatusBar::TookFocus() const
{
	return ImGui::TookFocus(barName) || ImGui::TookFocus(listName);
}

void EditorStatusBar::Raise() const
{
	if (ImGuiWindow* window = ImGui::FindWindowByName(barName))
		ImGui::BringWindowToDisplayFront(window);
}

bool EditorStatusBar::DismissTasks()
{
	const bool clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right);
	// The tasks in the bar close the list themselves when the mouse is released.
	if (!tasksOpen || !clicked || tasksHovered)
		return false;

	const ImGuiWindow* hovered = ImGui::GetCurrentContext()->HoveredWindow;
	if (hovered && hovered->RootWindow->ID == ImHashStr(listName))
		return false;
	tasksOpen = false;
	return true;
}

void EditorStatusBar::CloseTasks()
{
	tasksOpen = false;
}
