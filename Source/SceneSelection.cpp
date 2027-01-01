#include "SceneSelection.h"
#include "Camera.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "Gizmos/Gizmos.h"
#include "MeshQueries.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "SceneGizmos.h"
#include "ScriptRuntime.h"
#include "VisualPick.h"
#include "Graphics.h"
#include <algorithm>
#include <climits>
#include <unordered_set>
#include <utility>

namespace
{
	constexpr ImU32 referenceColor = IM_COL32(255, 164, 64, 255);

	GameObject* ReferenceTarget(GameObject* root, const SceneGizmos& gizmos, GameObject* icon, const Inspector::ReferencePick& pick)
	{
		const Gizmos::Detail::Viewport& view = Gizmos::Detail::view;
		const ImVec2 mouse = ImGui::GetMousePos();
		const EditorHierarchy& hierarchy = EditorProperties::Instance()->hierarchy;
		ImDrawList* list = ImGui::GetWindowDrawList();
		// Spatial waypoints without geometry must also be pickable.
		float nearest = 9.f * 9.f;
		GameObject* point = nullptr;
		auto visit = [&](auto& self, GameObject* object) -> void
		{
			if (hierarchy.Hidden(object))
				return;
			ComponentTransform* pose = object->GetComponent<ComponentTransform>(TRANSFORM);
			float2 p;
			if (pose && !gizmos.HasIcon(object) && !object->GetComponent(MESH_RENDERER) && pick.Compatible(*object) &&
				Gizmos::Detail::Project(pose->GetWorldMatrix().Transposed().TranslatePart(), p))
			{
				list->AddCircleFilled({p.x, p.y}, 4.f, IM_COL32(18, 19, 20, 230));
				list->AddCircle({p.x, p.y}, 4.f, referenceColor, 12, 1.5f);
				const float d = (p.x - mouse.x) * (p.x - mouse.x) + (p.y - mouse.y) * (p.y - mouse.y);
				if (d < nearest)
				{
					nearest = d;
					point = object;
				}
			}
			for (GameObject* child : object->children)
				self(self, child);
		};
		visit(visit, root);
		if (icon)
			return icon;
		if (point)
			return point;

		// Use the same triangle query as Scene placement. Hover and click refer to
		// the same frame and never queue a readback that could change the selection.
		const LineSegment ray = view.camera->ScreenPointToRay(
			{2.f * (mouse.x - view.origin.x) / view.size.x - 1.f, 1.f - 2.f * (mouse.y - view.origin.y) / view.size.y});
		const float3 direction = (ray.b - ray.a).Normalized();
		const Scripts::RayQuery query{{ray.a.x, ray.a.y, ray.a.z}, {direction.x, direction.y, direction.z}, ray.Length(), -1, 0, 2,
			hierarchy.hidden.empty() ? 1 : INT_MAX};
		const Scripts::RayResult* hits = nullptr;
		MeshQueries::Invalidate();
		const int count = MeshQueries::Cast(root, query, &hits);
		for (int i = 0; i < count; ++i)
		{
			GameObject* node = Scripts::Find(root, hits[i].owner);
			if (node && !hierarchy.Hidden(node))
				return node;
		}
		return nullptr;
	}
}

ImRect SceneSelection::MeshBounds(GameObject& object)
{
	ImRect bounds(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
	ComponentMeshRenderer* mesh = object.GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
	float4x4 world;
	AABB box;
	if (!mesh || !mesh->Bounds(world, box))
		return bounds;
	for (int i = 0; i < 8; ++i)
	{
		float2 pixel;
		if (Gizmos::Detail::Project(box.CornerPoint(i), pixel))
			bounds.Add(ImVec2(pixel.x, pixel.y));
	}
	return bounds;
}

void SceneSelection::References(SceneGizmos& gizmos, GameObject* icon, bool hovered)
{
	Inspector::ReferencePick& pick = EditorProperties::Instance()->referencePick;
	GameObject* root = SceneProperties::Instance()->root;
	if (pick.Active())
	{
		const bool cluster = hovered && gizmos.OverCluster();
		if (cluster && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
			gizmos.OpenCluster(true);
		if (GameObject* chosen = gizmos.ChooseNode(true))
			pick.Choose(chosen);
		GameObject* node = root && hovered && !cluster ? ReferenceTarget(root, gizmos, icon, pick) : nullptr;
		pick.Point(node, hovered && !cluster);
	}
	const std::string id = pick.Highlight();
	if (!root || id.empty())
		return;
	GameObject* node = Scripts::Find(root, id);
	if (!node || EditorProperties::Instance()->hierarchy.Hidden(node))
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImRect bounds = MeshBounds(*node);
	if (!bounds.IsInverted())
	{
		bounds.Expand(3.f);
		list->AddRect(bounds.Min, bounds.Max, referenceColor, 3.f, 2.f);
		return;
	}
	ComponentTransform* pose = node->GetComponent<ComponentTransform>(TRANSFORM);
	float2 pixel;
	if (pose && Gizmos::Detail::Project(pose->GetWorldMatrix().Transposed().TranslatePart(), pixel))
	{
		list->AddCircle({pixel.x, pixel.y}, 12.f, referenceColor, 24, 2.f);
	}
}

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
	SceneProperties* selection = SceneProperties::Instance();
	const EditorHierarchy& tree = EditorProperties::Instance()->hierarchy;
	completed = requested;
	// A context click on a member of the selection keeps the group intact.
	if (mode == Mode::Replace && (requested != Action::Context || hits.empty()))
		selection->UnselectGO();
	// A custom script badge and a mesh can refer to the same node.
	std::unordered_set<std::string> ids(hits.begin(), hits.end());
	ids.insert(icons.begin(), icons.end());
	auto select = [&](auto& self, GameObject* node) -> void
	{
		if (!node || ids.empty())
			return;
		if (ids.erase(node->uuid) && !tree.Hidden(node) && (!box || !tree.Locked(node)))
		{
			if (requested == Action::Context && !node->selected)
				selection->UnselectGO();
			selection->SetSelected(node, mode != Mode::Toggle || !node->selected);
		}
		for (GameObject* child : node->children)
			self(self, child);
	};
	select(select, selection->root);
	icons.clear();
}

void SceneSelection::Poll(VisualPick& picking, uint64_t generation)
{
	SceneProperties* selection = SceneProperties::Instance();
	if (scene != generation || revision != selection->selectionRevision || lastFrame != ImGui::GetFrameCount() - 1 ||
		ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		pressed = contextClick = false;
		completed = Action::Select;
		picking.Cancel();
		icons.clear();
	}
	else
	{
		std::vector<std::string> hits;
		if (picking.Poll(hits))
			Apply(hits);
	}
	scene = generation;
	revision = selection->selectionRevision;
}

void SceneSelection::Draw(VisualPick& picking, SceneGizmos& gizmos, GameObject* icon, ImVec2 origin, ImVec2 size, bool hovered)
{
	lastFrame = ImGui::GetFrameCount();
	const ImGuiIO& io = ImGui::GetIO();
	if (GameObject* chosen = gizmos.ChooseNode(false))
	{
		std::vector<std::string> hits{chosen->uuid};
		Apply(hits);
		return;
	}
	if (io.MouseDown[2] || io.MouseWheel || ImGui::GetDragDropPayload() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) ||
		!ImGui::IsMousePosValid())
	{
		pressed = contextClick = false;
		return;
	}
	if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
		contextClick = hovered;
	if (contextClick &&
		(!hovered || io.MouseDown[0] || ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Right, 2.f) || ImGui::IsKeyDown(ImGuiKey_W) ||
			ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_S) || ImGui::IsKeyDown(ImGuiKey_D) || ImGui::IsKeyDown(ImGuiKey_Q) ||
			ImGui::IsKeyDown(ImGuiKey_E)))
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
		pressedCluster = gizmos.OverCluster();
		requested = context ? Action::Context : Action::Select;
		if (!context && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			requested = Action::Inspect;
		mode = Mode::Replace;
		if (requested == Action::Select)
		{
			if (io.KeyCtrl)
				mode = Mode::Toggle;
			else if (io.KeyShift)
				mode = Mode::Add;
		}
	}
	if (!pressed)
		return;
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
		ImDrawList* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(area.Min, area.Max, ImGui::GetColorU32(ImGuiCol_HeaderActive, .35f));
		list->AddRect(area.Min, area.Max, ImGui::GetColorU32(ImGuiCol_TextLink));
	}
	if (!released)
		return;
	pressed = false;
	if (!box && pressedCluster)
	{
		if (hovered)
			gizmos.OpenCluster(false);
		return;
	}
	if (!box && !pressedIcon.empty())
	{
		std::vector<std::string> hits{pressedIcon};
		Apply(hits);
		return;
	}
	if (!Graphics::Recording())
		return;
	if (box)
		gizmos.IconsIn(area, icons);
	// The framebuffer is bottom-up. Include both boundary pixels even on a reverse drag.
	const int width = int(size.x), height = int(size.y);
	auto column = [&](float x)
	{
		return std::clamp(int((x - origin.x) * width / size.x), 0, width - 1);
	};
	auto row = [&](float y)
	{
		return std::clamp(int((y - origin.y) * height / size.y), 0, height - 1);
	};
	const int left = column(area.Min.x), bottom = row(area.Max.y);
	picking.Request(left, height - 1 - bottom, column(area.Max.x) - left + 1, bottom - row(area.Min.y) + 1);
}
