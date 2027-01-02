#define IMGUI_DEFINE_MATH_OPERATORS
#include "EditorWorkspace.h"
#include "PanelEditor.h"
#include "EditorLayouts.h"
#include "PanelMaximizer.h"
#include "SceneFind.h"
#include "SceneToolbar.h"
#include "Window.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <utility>

namespace
{
	ImGuiID DockSpaceId()
	{
		return ImHashStr("Editor/Panels");
	}

	// Library and Ember Chat stay with the user in every view.
	bool Drawer(const std::string& name)
	{
		return name == "Library" || name == "Ember Chat";
	}

	ImGuiWindow* FloatingRoot(const Window& panel)
	{
		if (!panel.enabled || panel.Backdrop() || Drawer(panel.name) || EditorWorkspace::Docked(panel))
			return nullptr;
		ImGuiWindow* window = ImGui::FindWindowByName(panel.name.c_str());
		return window && window->WasActive ? window->RootWindowDockTree : nullptr;
	}

	void Align(float& delta, float difference)
	{
		if (std::abs(difference) < std::abs(delta))
			delta = difference;
	}
}

EditorWorkspace::EditorWorkspace(const std::vector<Window*>& windows) : windows(windows)
{
}

EditorWorkspace::Panels EditorWorkspace::Visible() const
{
	Panels result;
	for (const Window* window : windows)
	{
		if (!window->Backdrop() && (window->enabled || window->hidden))
			result.insert(window->name);
	}
	return result;
}

void EditorWorkspace::Apply(const Panels& panels)
{
	for (Window* window : windows)
	{
		if (window->Backdrop())
			continue;
		window->enabled = panels.contains(window->name);
		window->keepFocus = window->enabled;
	}
}

void EditorWorkspace::ForgetHidden()
{
	if (playing)
		playTools.clear();
	else
		hidden.clear();
	behind.clear();
	hiddenBehind.clear();
}

void EditorWorkspace::Start()
{
	if (ImGui::GetIO().IniFilename && !std::filesystem::exists(ImGui::GetIO().IniFilename))
		defaultDocking = true;
	hidden = Visible();
	Apply({});
}

void EditorWorkspace::Toggle(PanelMaximizer& maximizer, SceneFind* find)
{
	maximizer.Reset();
	Panels& saved = playing ? playTools : hidden;
	Panels visible = Visible();
	// Find participates in hide/restore without becoming a dockable or saved panel.
	constexpr const char* findKey = "##SceneFind";
	if (find && find->IsOpen())
	{
		visible.insert(findKey);
		find->Close();
	}
	if (visible.empty())
	{
		Apply(saved);
		if (find && saved.contains(findKey))
			find->Open();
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
	if (playing == active)
		return;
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

void EditorWorkspace::SetCovered(bool active, PanelMaximizer& maximizer)
{
	if (covered == active)
		return;
	covered = active;
	maximizer.Reset();
	const Panels front = Visible();
	Panels next = std::exchange(behind, {});
	for (const Window* window : windows)
	{
		if (!front.contains(window->name))
			continue;
		// An editor in a window of its own also stays.
		if (Drawer(window->name) || dynamic_cast<const PanelEditor*>(window))
			next.insert(window->name);
		else
			behind.insert(window->name);
	}
	std::swap(hidden, hiddenBehind);
	Apply(next);
}

void EditorWorkspace::BeforeFrame()
{
	if (playing)
		return;
	if (!hidden.empty() && !Visible().empty())
		hidden.clear();
	if (editLayout.empty())
		return;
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
		if (!editing.empty())
			return editing.contains(panel.name);
		return hidden.contains(panel.name);
	}
	if (behind.contains(panel.name) || hiddenBehind.contains(panel.name))
		return true;
	return panel.enabled || panel.hidden || hidden.contains(panel.name);
}

void EditorWorkspace::Place(const Window& panel)
{
	const ImRect area = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport())->GetBuildWorkRect();
	const ImVec2 room = area.GetSize();
	const float margin = ImMin(16.f, room.y * .03f);
	const ImVec2 limit = ImMax(room - ImVec2(margin, margin) * 2, ImVec2(1, 1));
	// Leave room on both sides for the Inspector and Ember Chat even in a smaller editor window.
	const float sideWidth = ImClamp(room.x * .27f, 340.f, 510.f);
	const float centerWidth = ImClamp(limit.x - 2 * sideWidth - margin, 260.f, 410.f);
	ImVec2 size = ImMin(limit, {780, 560});
	ImVec2 pivot(.5f, .5f);
	ImVec2 offset(margin, margin);
	if (panel.name == "Hierarchy")
	{
		const ImGuiWindow* scene = ImGui::FindWindowByName("Scene Editor");
		if (scene && scene->Active)
			offset.y += SceneToolbar::Height();
		const float aboveCenter = room.y * .5f - offset.y;
		const float height = ImMin(aboveCenter, ImMax(225.f, room.y * .38f));
		size = ImMin(limit, {centerWidth, ImMax(150.f, height)});
		pivot.y = 0;
	}
	else if (panel.name == "Inspector")
	{
		size = ImMin(limit, {sideWidth, ImMin(780.f, room.y * .78f)});
		pivot.x = 0;
	}

	ImGui::SetNextWindowSize(size, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowPos(area.Min + offset + limit * pivot, ImGuiCond_FirstUseEver, pivot);
}

void EditorWorkspace::BuildDefaultDocking(ImVec2 size) const
{
	const ImGuiID root = DockSpaceId();
	ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
	ImGui::DockBuilderSetNodeSize(root, size);
	const float room = ImGui::GetMainViewport()->WorkSize.x;
	const float side = ImClamp(room * .24f, 280.f, 465.f);
	ImGuiID hierarchy = ImGui::DockBuilderSplitNode(root, ImGuiDir_Left, side / room, nullptr, nullptr);
	const ImGuiID inspector = ImGui::DockBuilderSplitNode(hierarchy, ImGuiDir_Down, .5f, nullptr, &hierarchy);
	ImGui::DockBuilderDockWindow("Hierarchy", hierarchy);
	ImGui::DockBuilderDockWindow("Inspector", inspector);
	for (Window* window : windows)
	{
		if (window->name == "Inspector")
			window->tabBarHidden = true;
	}
	ImGui::DockBuilderFinish(root);
}

void EditorWorkspace::DrawDockSpace(ImVec2 inset)
{
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowPos(viewport->WorkPos);
	ImGui::SetNextWindowSize(ImMax(viewport->WorkSize - inset, ImVec2(1, 1)));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
		ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNavFocus;
	ImGui::Begin("##DockSpace", nullptr, flags);
	ImGui::PopStyleVar(3);
	if (defaultDocking)
	{
		defaultDocking = false;
		BuildDefaultDocking(ImGui::GetWindowSize());
	}
	// The view behind shows through the empty center and gets its mouse input.
	ImGui::DockSpace(DockSpaceId(), {0, 0}, ImGuiDockNodeFlags_PassthruCentralNode | ImGuiDockNodeFlags_NoDockingOverCentralNode);
	ImGui::End();

	// A maximized panel covers the center. The view keeps its size behind it.
	const ImGuiDockNode* center = ImGui::DockBuilderGetCentralNode(DockSpaceId());
	if (center)
		viewArea = center->Rect();
}

bool EditorWorkspace::Docked(const Window& panel)
{
	ImGuiID place = 0;
	if (const ImGuiWindow* window = ImGui::FindWindowByName(panel.name.c_str()))
		place = window->DockId;
	else if (const ImGuiWindowSettings* saved = ImGui::FindWindowSettingsByID(ImHashStr(panel.name.c_str())))
		place = saved->DockId;
	ImGuiDockNode* node = ImGui::DockContextFindNodeByID(ImGui::GetCurrentContext(), place);
	return node && ImGui::DockNodeGetRootNode(node)->ID == DockSpaceId();
}

void EditorWorkspace::ResetDocking()
{
	ImGui::DockBuilderRemoveNode(DockSpaceId());
	defaultDocking = true;
}

void EditorWorkspace::AlignWindows() const
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	ImGuiWindow* moving = context.MovingWindow;
	if (!moving || context.IO.KeyAlt || !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
		return;
	ImGuiWindow* root = moving->RootWindowDockTree;
	if (root->Flags & ImGuiWindowFlags_NoMove)
		return;
	if (!std::ranges::any_of(windows, [root](const Window* panel)
	{
		return FloatingRoot(*panel) == root;
	}))
		return;

	constexpr float threshold = 9;
	const ImRect rect = root->Rect();
	ImVec2 delta(threshold, threshold);
	auto edges = [&](const ImRect& target, bool neighbors)
	{
		for (int axis = 0; axis < 2; ++axis)
		{
			const int other = 1 - axis;
			if (target.Max[other] < rect.Min[other] - threshold || target.Min[other] > rect.Max[other] + threshold)
				continue;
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
	edges(viewArea, false);
	for (const ImGuiPlatformMonitor& monitor : ImGui::GetPlatformIO().Monitors)
		edges({monitor.WorkPos, monitor.WorkPos + monitor.WorkSize}, false);
	for (const Window* panel : windows)
	{
		ImGuiWindow* other = FloatingRoot(*panel);
		if (other && other != root)
			edges(other->Rect(), true);
	}
	if (delta.x == threshold)
		delta.x = 0;
	if (delta.y == threshold)
		delta.y = 0;
	if (delta.x || delta.y)
		ImGui::SetWindowPos(root, rect.Min + delta);
}

void EditorWorkspace::DrawShadows() const
{
	for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
	{
		if (!window->Active || window->Hidden || window->Viewport != ImGui::GetMainViewport())
			continue;
		// The panels inside an editor have no shadow of their own.
		const bool floating = window->DockNodeAsHost && !(window->Flags & ImGuiWindowFlags_ChildWindow);
		if (!floating &&
			!std::ranges::any_of(windows, [window](const Window* panel)
		{
			return FloatingRoot(*panel) == window;
		}))
			continue;
		ImDrawList* draw = window->DrawList;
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

const ImRect& EditorWorkspace::ViewArea() const
{
	return viewArea;
}
