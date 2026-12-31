#define IMGUI_DEFINE_MATH_OPERATORS
#include "EditorWorkspace.h"
#include "EditorLayouts.h"
#include "PanelMaximizer.h"
#include "SceneFind.h"
#include "SceneToolbar.h"
#include "Window.h"

#include <algorithm>
#include <cmath>

namespace
{
	bool Backdrop(const Window& panel)
	{
		return panel.name == "Scene" || panel.name == "Game";
	}

	ImGuiWindow* FloatingRoot(const Window& panel)
	{
		if (!panel.enabled || Backdrop(panel) || panel.name == "Library" || panel.name == "Ember Chat") return nullptr;
		auto* window = ImGui::FindWindowByName(panel.name.c_str());
		return window && window->WasActive ? window->RootWindowDockTree : nullptr;
	}

	void Align(float& delta, float difference)
	{
		if (std::abs(difference) < std::abs(delta)) delta = difference;
	}
}

EditorWorkspace::EditorWorkspace(const std::vector<Window*>& windows) : windows(windows)
{
}

EditorWorkspace::Panels EditorWorkspace::Visible() const
{
	Panels result;
	for (const auto* window : windows)
	{
		if (!Backdrop(*window) && (window->enabled || window->hidden)) result.insert(window->name);
	}
	return result;
}

void EditorWorkspace::Apply(const Panels& panels)
{
	for (auto* window : windows)
	{
		if (Backdrop(*window)) continue;
		window->enabled = panels.contains(window->name);
		window->keepFocus = window->enabled;
	}
}

void EditorWorkspace::ForgetHidden()
{
	if (playing) playTools.clear();
	else hidden.clear();
}

void EditorWorkspace::Start()
{
	hidden = Visible();
	Apply({});
}

void EditorWorkspace::Toggle(PanelMaximizer& maximizer, SceneFind* find)
{
	maximizer.Reset();
	auto& saved = playing ? playTools : hidden;
	auto visible = Visible();
	// Find participates in hide/restore without becoming a dockable or saved panel.
	constexpr auto findKey = "##SceneFind";
	if (find && find->IsOpen())
	{
		visible.insert(findKey);
		find->Close();
	}
	if (visible.empty())
	{
		Apply(saved);
		if (find && saved.contains(findKey)) find->Open();
		saved.clear();
	}
	else
	{
		saved = std::move(visible);
		Apply({});
	}
}

void EditorWorkspace::SetPlaying(bool active, PanelMaximizer& maximizer)
{
	if (playing == active) return;
	maximizer.Reset();
	playing = active;
	if (playing)
	{
		editing = Visible();
		editLayout = EditorLayouts::CaptureDocking();
		iniFilename = ImGui::GetIO().IniFilename;
		ImGui::GetIO().IniFilename = nullptr;
		Apply({});
	}
	else
	{
		Apply(editing);
		editing.clear();
		playTools.clear();
	}
}

void EditorWorkspace::BeforeFrame()
{
	if (playing) return;
	if (!hidden.empty() && !Visible().empty()) hidden.clear();
	if (editLayout.empty()) return;
	// Restore dock nodes between frames, after any tool opened during Play has finished drawing.
	ImGui::LoadIniSettingsFromMemory(editLayout.data(), editLayout.size());
	editLayout.clear();
	ImGui::GetIO().IniFilename = iniFilename;
	ImGui::MarkIniSettingsDirty();
}

bool EditorWorkspace::SavedOpen(const Window& panel) const
{
	if (playing)
	{
		if (!editing.empty()) return editing.contains(panel.name);
		return hidden.contains(panel.name);
	}
	return panel.enabled || panel.hidden || hidden.contains(panel.name);
}

void EditorWorkspace::Place(const Window& panel)
{
	const ImRect area = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport())->GetBuildWorkRect();
	const ImVec2 room = area.GetSize();
	const float margin = ImMin(16.f, room.y * .03f);
	const ImVec2 limit = ImMax(room - ImVec2(margin, margin) * 2, ImVec2(1, 1));
	// Leave room on both sides for the Inspector and Ember Chat even in a smaller editor window.
	const float sideWidth = ImMin(ImClamp(room.x * .27f, 340.f, 510.f), ImMax(280.f, room.x * .31f));
	const float centerWidth = ImClamp(limit.x - 2 * sideWidth - margin, 260.f, 410.f);
	ImVec2 size = ImMin(limit, {780, 560});
	ImVec2 pivot(.5f, .5f);
	ImVec2 offset(margin, margin);
	if (panel.name == "Hierarchy")
	{
		const ImGuiWindow* scene = ImGui::FindWindowByName("Scene");
		if (scene && scene->Active) offset.y += SceneToolbar::Height();
		size = ImMin(limit, {centerWidth, ImMax(225.f, room.y * .38f)});
		pivot.y = 0;
	}
	else if (panel.name == "Vault")
	{
		size = ImMin(limit, {961, 690});
	}

	ImGui::SetNextWindowSize(size, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowPos(area.Min + offset + limit * pivot, ImGuiCond_FirstUseEver, pivot);
}

void EditorWorkspace::AlignWindows() const
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	ImGuiWindow* moving = context.MovingWindow;
	if (!moving || context.IO.KeyAlt || !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) return;
	ImGuiWindow* root = moving->RootWindowDockTree;
	if (root->Flags & ImGuiWindowFlags_NoMove) return;
	if (!std::ranges::any_of(windows, [root](const Window* panel) { return FloatingRoot(*panel) == root; })) return;

	constexpr float threshold = 9;
	const ImRect rect = root->Rect();
	ImVec2 delta(threshold, threshold);
	auto edges = [&](const ImRect& target, bool neighbors)
	{
		for (int axis = 0; axis < 2; ++axis)
		{
			const int other = 1 - axis;
			if (target.Max[other] < rect.Min[other] - threshold || target.Min[other] > rect.Max[other] + threshold) continue;
			Align(delta[axis], target.Min[axis] - rect.Min[axis]);
			Align(delta[axis], target.Max[axis] - rect.Max[axis]);
			if (neighbors)
			{
				Align(delta[axis], target.Max[axis] - rect.Min[axis]);
				Align(delta[axis], target.Min[axis] - rect.Max[axis]);
			}
		}
	};
	const ImGuiViewport* main = ImGui::GetMainViewport();
	edges({main->WorkPos, main->WorkPos + main->WorkSize}, false);
	for (const ImGuiPlatformMonitor& monitor : ImGui::GetPlatformIO().Monitors)
		edges({monitor.WorkPos, monitor.WorkPos + monitor.WorkSize}, false);
	for (const Window* panel : windows)
	{
		ImGuiWindow* other = FloatingRoot(*panel);
		if (other && other != root) edges(other->Rect(), true);
	}
	if (delta.x == threshold) delta.x = 0;
	if (delta.y == threshold) delta.y = 0;
	if (delta.x || delta.y) ImGui::SetWindowPos(root, rect.Min + delta);
}

void EditorWorkspace::DrawShadows() const
{
	for (auto* window : ImGui::GetCurrentContext()->Windows)
	{
		if (!window->Active || window->Hidden || !window->DockNodeAsHost ||
			window->Viewport != ImGui::GetMainViewport()) continue;
		auto* draw = window->DrawList;
		const ImRect rect = window->Rect();
		draw->PushClipRectFullScreen();
		for (int i = 1; i <= 6; ++i)
		{
			const ImVec2 inset{float(i), float(i)};
			draw->AddRect(rect.Min - inset, rect.Max + inset, IM_COL32(0, 0, 0, 31 - 4 * i), 5.f + i);
		}
		draw->PopClipRect();
	}
}
