#include "ScenePlacement.h"
#include "SceneSettings.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "MeshQueries.h"
#include "ModuleEditor.h"
#include "ScriptRuntime.h"
#include "ImGui/imgui_internal.h"
#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>
#include <vector>

ScenePlacement ScenePlacement::Trace(GameObject& root, const Camera& camera, const SceneGrid& grid, const LineSegment& ray)
{
	const float3 direction = (ray.b - ray.a).Normalized();
	const float length = ray.Length();
	const EditorHierarchy& hierarchy = EditorProperties::Instance()->hierarchy;
	// MeshQueries returns ordered triangle hits. Only request more than one if we can see through a hidden object.
	const Scripts::RayQuery query{
		{ray.a.x, ray.a.y, ray.a.z}, {direction.x, direction.y, direction.z}, length, -1, 0, 2, hierarchy.hidden.empty() ? 1 : INT_MAX};
	const Scripts::RayResult* hits = nullptr;
	MeshQueries::Invalidate();
	const int count = MeshQueries::Cast(&root, query, &hits);
	for (int i = 0; i < count; ++i)
	{
		const Scripts::RayResult& hit = hits[i];
		if (!hierarchy.hidden.empty() && hierarchy.Hidden(Scripts::Find(&root, hit.owner)))
			continue;
		return {float3(hit.point), float3(hit.normal), Target::Surface};
	}

	const ScenePlane plane = grid.Plane(camera);
	float3 normal = float3::unitY;
	if (plane == ScenePlane::XY)
		normal = float3::unitZ;
	if (plane == ScenePlane::YZ)
		normal = float3::unitX;
	normal = grid.Rotation().Transform(normal);
	const float slope = normal.Dot(direction);
	if (std::abs(slope) > 1e-5f)
	{
		const float distance = normal.Dot(grid.position - ray.a) / slope;
		if (distance >= 0 && distance <= length)
		{
			return {ray.a + direction * distance, slope < 0 ? normal : -normal, Target::Grid};
		}
	}
	return {ray.a + direction * (std::min)(5.f, length), float3::zero, Target::Distance};
}

void ScenePlacement::Preview(const Camera& camera) const
{
	const ImVec2 mouse = ImGui::GetMousePos();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	const ImU32 accent = ImGui::GetColorU32(ImGuiCol_TextLink);
	// Foreshorten the contact ring and show which side of a wall or slope will receive the object.
	const CameraLens& lens = camera.frustum;
	const float nx = normal.Dot(lens.WorldRight());
	const float ny = -normal.Dot(lens.up);
	const float angle = std::atan2(ny, nx);
	const float facing = target == Target::Distance ? 1.f : std::abs(normal.Dot(lens.front));
	const ImVec2 radii((std::max)(3.f, 15.f * facing), 15);
	draw->AddEllipse(mouse, radii, IM_COL32(0, 0, 0, 180), angle, 32, 4.f);
	draw->AddEllipse(mouse, radii, accent, angle, 32, 2.f);
	draw->AddLine(mouse, {mouse.x + 24 * nx, mouse.y + 24 * ny}, accent, 2.f);
	draw->AddCircleFilled(mouse, 3, accent);

	const char* label = "Free";
	if (target == Target::Surface)
		label = "Surface";
	if (target == Target::Grid)
		label = "Grid";
	char text[128];
	ImFormatString(text, sizeof(text), "%s   %.2f, %.2f, %.2f   Esc to cancel", label, point.x, point.y, point.z);
	const ImVec2 size = ImGui::CalcTextSize(text);
	const float x = ImGui::GetItemRectMin().x + 8;
	const float y = ImGui::GetItemRectMax().y - 8;
	draw->AddRectFilled({x, y - size.y - 12}, {x + size.x + 16, y}, ImGui::GetColorU32(ImGuiCol_PopupBg), 4);
	draw->AddText({x + 8, y - size.y - 6}, ImGui::GetColorU32(ImGuiCol_Text), text);
}

void ScenePlacement::Apply(GameObject& object) const
{
	// Align the whole model to the contact plane, even when its pivot is offset or its meshes are nested.
	AABB bounds;
	bounds.SetNegativeInfinity();
	float lowest = FLT_MAX;
	std::vector<ComponentTransform*> roots;
	auto measure = [&](auto& self, GameObject* node, bool active) -> void
	{
		active = active && node->active;
		ComponentMeshRenderer* renderer = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		ComponentTransform* pose = node->GetComponent<ComponentTransform>(TRANSFORM);
		// An Empty Node has no Transform. Its spatial children move together in world space.
		if (pose && (node == &object || !node->parent->GetComponent(TRANSFORM)))
			roots.push_back(pose);
		const Meshe* mesh = active && renderer && renderer->active && pose ? renderer->VisualMesh() : nullptr;
		if (mesh)
		{
			const float4x4 world = pose->GetWorldMatrix().Transposed();
			bounds.Enclose(MeshQueries::WorldBounds(mesh->localAABB, world));
			if (target != Target::Distance)
			{
				for (const Vertex& vertex : mesh->vertices)
				{
					lowest = (std::min)(lowest, normal.Dot(world.TransformPos(vertex.position)));
				}
			}
		}
		for (GameObject* child : node->children)
			self(self, child, active);
	};
	measure(measure, &object, true);
	if (roots.empty())
		return;
	const float3 pivot = roots.front()->GetWorldMatrix().Transposed().TranslatePart();
	const float3 center = bounds.IsFinite() ? bounds.CenterPoint() : pivot;
	float3 delta = point - center;
	if (lowest != FLT_MAX)
		delta += normal * (normal.Dot(center) - lowest);
	if (!delta.IsFinite())
		return;
	for (ComponentTransform* pose : roots)
	{
		GameObject* parent = pose->owner->parent;
		ComponentTransform* basis = parent ? parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
		if (!basis)
		{
			pose->position += delta;
			continue;
		}
		float4x4 inverse = basis->GetWorldMatrix().Transposed();
		if (!inverse.Inverse(1e-8f))
		{
			LOG(LOG_TYPE::ATTENTION, "Cannot position %s under a parent with zero scale.", object.name.c_str());
			return;
		}
		pose->position += inverse.TransformDir(delta);
	}
	MeshQueries::Invalidate();
}
