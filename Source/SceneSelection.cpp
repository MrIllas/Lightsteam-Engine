#include "SceneSelection.h"
#include "GameObject.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "SceneGizmos.h"
#include "VisualPick.h"
#include "Graphics.h"
#include <algorithm>
#include <unordered_set>
#include <utility>

bool SceneSelection::Pressed() const
{
	return pressed;
}

SceneSelection::Action SceneSelection::TakeAction()
{
	return std::exchange(completed, Action::Select);
}

void SceneSelection::Apply(std::vector<std::string>& hits)
{
	auto* selection = SceneProperties::Instance();
	const auto& tree = EditorProperties::Instance()->hierarchy;
	completed = requested;
	// A context click on a member of the selection keeps the group intact.
	if (mode == Mode::Replace && (requested != Action::Context || hits.empty())) selection->UnselectGO();
	// A node can have both a mesh and several visible icons. Toggle it only once.
	std::unordered_set<std::string> ids(hits.begin(), hits.end());
	ids.insert(icons.begin(), icons.end());
	auto select = [&](auto& self, GameObject* node) -> void
	{
		if (!node || ids.empty()) return;
		if (ids.erase(node->uuid) && !tree.Hidden(node) && (!box || !tree.Locked(node)))
		{
			if (requested == Action::Context && !node->selected) selection->UnselectGO();
			selection->SetSelected(node, mode != Mode::Toggle || !node->selected);
		}
		for (auto* child : node->children) self(self, child);
	};
	select(select, selection->root);
	icons.clear();
}

void SceneSelection::Poll(VisualPick& picking, uint64_t generation)
{
	auto* selection = SceneProperties::Instance();
	if (scene != generation || revision != selection->selectionRevision ||
		lastFrame != ImGui::GetFrameCount() - 1 || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		pressed = contextClick = false;
		completed = Action::Select;
		picking.Cancel();
		icons.clear();
	}
	else
	{
		std::vector<std::string> hits;
		if (picking.Poll(hits)) Apply(hits);
	}
	scene = generation;
	revision = selection->selectionRevision;
}

void SceneSelection::Draw(VisualPick& picking, const SceneGizmos& gizmos, GameObject* icon,
	ImVec2 origin, ImVec2 size, bool hovered)
{
	lastFrame = ImGui::GetFrameCount();
	const auto& io = ImGui::GetIO();
	if (io.MouseDown[2] || io.MouseWheel || ImGui::GetDragDropPayload() ||
		ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || !ImGui::IsMousePosValid())
	{
		pressed = contextClick = false;
		return;
	}
	if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) contextClick = hovered;
	if (contextClick && (!hovered || io.MouseDown[0] || ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Right, 2.f) ||
		ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_S) ||
		ImGui::IsKeyDown(ImGuiKey_D) || ImGui::IsKeyDown(ImGuiKey_Q) || ImGui::IsKeyDown(ImGuiKey_E)))
	{
		contextClick = false;
	}
	if (io.MouseDown[1])
	{
		pressed = false;
		return;
	}
	const bool context = contextClick && ImGui::IsMouseReleased(ImGuiMouseButton_Right);
	contextClick = false;
	if (context || (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))
	{
		picking.Cancel();
		icons.clear();
		pressed = true;
		box = false;
		start = io.MousePos;
		pressedIcon = icon ? icon->uuid : "";
		requested = context ? Action::Context : Action::Select;
		if (!context && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) requested = Action::Inspect;
		mode = Mode::Replace;
		if (requested == Action::Select)
		{
			if (io.KeyCtrl) mode = Mode::Toggle;
			else if (io.KeyShift) mode = Mode::Add;
		}
	}
	if (!pressed) return;
	const bool released = context || ImGui::IsMouseReleased(ImGuiMouseButton_Left);
	if (!io.MouseDown[0] && !released)
	{
		pressed = false;
		return;
	}
	if (!context && ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left))
	{
		box = true;
		requested = Action::Select;
	}
	ImRect area(start, start);
	if (box)
	{
		area.Add(io.MousePos);
		area.ClipWithFull({origin, {origin.x + size.x, origin.y + size.y}});
		auto* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(area.Min, area.Max, ImGui::GetColorU32(ImGuiCol_HeaderActive, .35f));
		list->AddRect(area.Min, area.Max, ImGui::GetColorU32(ImGuiCol_TextLink));
	}
	if (!released) return;
	pressed = false;
	if (!box && !pressedIcon.empty())
	{
		std::vector<std::string> hits{pressedIcon};
		Apply(hits);
		return;
	}
	if (!Graphics::Recording()) return;
	if (box) gizmos.IconsIn(area, icons);
	// The framebuffer is bottom-up. Include both boundary pixels even on a reverse drag.
	const int width = int(size.x), height = int(size.y);
	auto column = [&](float x) { return std::clamp(int((x - origin.x) * width / size.x), 0, width - 1); };
	auto row = [&](float y) { return std::clamp(int((y - origin.y) * height / size.y), 0, height - 1); };
	const int left = column(area.Min.x), bottom = row(area.Max.y);
	picking.Request(left, height - 1 - bottom, column(area.Max.x) - left + 1, bottom - row(area.Min.y) + 1);
}
