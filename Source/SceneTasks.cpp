#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowScene.h"
#include "BackgroundJobManager.h"
#include "EditorTheme.h"

namespace
{
	using Status = BackgroundJobStatus;

	bool Active(Status status)
	{
		return status == Status::Running || status == Status::Cancelling;
	}

	void DrawRing(ImDrawList* draw, ImVec2 center, float radius, const BackgroundJobInfo* job)
	{
		const float stroke = ImMax(1.5f, radius * .3f);
		auto track = ImGui::GetColorU32(ImGuiCol_Text, job ? .22f : .76f);
		draw->AddCircle(center, radius, track, 24, stroke);
		if (!job)
		{
			draw->AddLine(center, center - ImVec2(0, radius * .6f), track, stroke);
			draw->AddLine(center, center + ImVec2(radius * .46f, radius * .22f), track, stroke);
			return;
		}
		if (!Active(job->status))
		{
			auto color = job->status == Status::Failed ? ImGui::GetColorU32(EditorTheme::Error) :
				job->status == Status::Completed ? ImGui::GetColorU32(EditorTheme::Success) : ImGui::GetColorU32(ImGuiCol_TextDisabled);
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
		auto* draw = ImGui::GetWindowDrawList();
		const float em = ImGui::GetFontSize();
		DrawRing(draw, pos + ImVec2(em, height * .5f), em * .42f, &job);
		char percentage[16];
		if (job.total) ImFormatString(percentage, sizeof(percentage), "%.4g%%", ImMin(100., 100. * job.done / job.total));
		if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(pos, pos + ImVec2(width, height)))
		{
			if (job.total) ImGui::SetTooltip("%s (%llu/%llu)", percentage, job.done, job.total);
			else if (job.done) ImGui::SetTooltip("%llu/?", job.done);
		}
		if (width < 7 * em) return;
		const int seconds = int(job.elapsed.count() / 1000);
		char elapsed[32];
		if (seconds >= 3600) ImFormatString(elapsed, sizeof(elapsed), "%dh %02dm", seconds / 3600, seconds / 60 % 60);
		else if (seconds >= 60) ImFormatString(elapsed, sizeof(elapsed), "%dm %02ds", seconds / 60, seconds % 60);
		else ImFormatString(elapsed, sizeof(elapsed), "%ds", seconds);
		const float y = pos.y + (height - em) * .5f;
		float right = pos.x + width - em * .75f;
		const auto muted = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		auto detail = [&](const char* text, ImU32 color)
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
			case Status::Completed: detail("Done", muted); break;
			case Status::Cancelled: detail("Cancelled", muted); break;
			case Status::Cancelling: detail("Stopping", muted); break;
			case Status::Failed: detail("Failed", ImGui::GetColorU32(EditorTheme::Error)); break;
			case Status::Running:
				if (job.total) detail(percentage, ImGui::GetColorU32(ImGuiCol_PlotHistogram));
				else detail("Running", muted);
				break;
			}
		}
		const float left = pos.x + em * 2;
		if (right > left) ImGui::RenderTextEllipsis(draw, {left, y}, {right, y + em}, right, job.name.c_str(), nullptr, nullptr);
	}
}

bool WindowScene::DrawTasks(ImVec2 origin, ImVec2 size, bool input, float& reserved)
{
	const float em = ImGui::GetFontSize();
	const float row = ImGui::GetFrameHeight() + 4;
	const float margin = 8;
	const float available = size.y - SceneToolbar::Height() - 2 * margin;
	if (size.x < row + 2 * margin || available < row) return false;
	auto& manager = BackgroundJobManager::Instance();
	const bool expanded = tasksOpen && available >= 2 * row && size.x >= 14 * em;
	const auto jobs = manager.Snapshot(expanded);
	const int count = int(jobs.size());
	const int visible = ImMin(ImMin(count, 3), int(available / row));
	float width = row;
	float height = row;
	if (expanded)
	{
		width = 26 * em;
		height = ImMin(row * (1 + ImClamp(count, 1, 8)) + 4, available * .5f + row);
	}
	else if (count)
	{
		width = 17 * em;
		height = row * visible;
	}
	width = ImMin(width, size.x - 2 * margin);
	const ImVec2 box(width, height);
	const auto pos = origin + size - box - ImVec2(margin, margin);
	const bool over = ImGui::IsMouseHoveringRect(pos, pos + box);
	reserved = height + margin;
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
		ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground;
	if (!input) flags |= ImGuiWindowFlags_NoInputs;
	ImGui::SetCursorScreenPos(pos);
	if (ImGui::BeginChild("BackgroundTasks", box, 0, flags))
	{
		auto* draw = ImGui::GetWindowDrawList();
		const auto tint = ImGui::GetColorU32(ImGuiCol_Text);
		const auto edge = ImGui::GetColorU32(ImGuiCol_Text, .18f);
		const float radius = expanded || visible > 1 ? em * .55f : height * .5f;
		draw->AddRectFilled(pos, pos + box, ImGui::GetColorU32(ImGuiCol_WindowBg, .96f), radius);
		draw->AddRect(pos, pos + box, edge, radius);
		ImGui::SetCursorPos({0, 0});
		if (!expanded)
		{
			if (ImGui::InvisibleButton("Show tasks", box, ImGuiButtonFlags_EnableNav)) tasksOpen = true;
			if (ImGui::IsItemHovered())
			{
				draw->AddRectFilled(pos, pos + box, ImGui::GetColorU32(ImGuiCol_ButtonHovered, .6f), radius);
				ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
				if (!count) ImGui::SetItemTooltip("Background Tasks");
			}
			if (!count) DrawRing(draw, pos + box * .5f, em * .46f, nullptr);
			for (int i = 0; i < visible; ++i)
			{
				const auto at = pos + ImVec2(0, row * i);
				const bool more = i == visible - 1 && count > visible && width >= 10 * em;
				DrawJob(jobs[i], at, more ? width - 3 * em : width, row, false);
				if (more) draw->AddText(at + ImVec2(width - 3 * em, (row - em) * .5f), tint, ("+" + std::to_string(count - visible)).c_str());
			}
		}
		else
		{
			const char* clear = width > 21 * em ? "Clear inactive" : "Clear";
			const float button = ImGui::CalcTextSize(clear).x + 2 * ImGui::GetStyle().FramePadding.x;
			const float title = width - button - em;
			if (ImGui::InvisibleButton("Collapse tasks", {title, row}, ImGuiButtonFlags_EnableNav)) tasksOpen = false;
			if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
			ImGui::RenderArrow(draw, pos + ImVec2(em * .65f, row * .5f - em * .4f), tint, ImGuiDir_Down, .8f);
			ImGui::RenderTextEllipsis(draw, pos + ImVec2(2 * em, (row - em) * .5f), pos + ImVec2(title, row),
				pos.x + title, "Background Tasks", nullptr, nullptr);
			ImGui::SetCursorPos({width - button - .5f * em, 2});
			ImGui::BeginDisabled(jobs.empty() || Active(jobs.back().status));
			if (ImGui::Button(clear)) manager.ClearInactive();
			ImGui::EndDisabled();
			draw->AddLine(pos + ImVec2(1, row), pos + ImVec2(width - 1, row), edge);
			ImGui::SetCursorPos({1, row + 1});
			if (ImGui::BeginChild("Jobs", {width - 2, height - row - 2}, 0, input ? 0 : ImGuiWindowFlags_NoInputs))
			{
				if (!count)
				{
					ImGui::SetCursorPos({em, (row - em) * .5f});
					ImGui::TextDisabled("No background tasks");
				}
				ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
				for (const auto& job : jobs)
				{
					const float span = ImGui::GetContentRegionAvail().x;
					DrawJob(job, ImGui::GetCursorScreenPos(), span, row, true);
					ImGui::Dummy({span, row});
				}
				ImGui::PopStyleVar();
			}
			ImGui::EndChild();
		}
	}
	ImGui::EndChild();
	return over;
}
