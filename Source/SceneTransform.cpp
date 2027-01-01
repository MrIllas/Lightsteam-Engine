#include "SceneTransform.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "ComponentTransform.h"
#include "Tools/MathGeoLibUtilities.h"
#include "ComponentMeshRenderer.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Physics.h"
#include "ImGuizmo/ImGuizmo.h"

namespace
{
	void Enclose(GameObject* object, AABB& bounds)
	{
		if (EditorProperties::Instance()->hierarchy.Hidden(object))
			return;
		float4x4 pose;
		AABB box;
		ComponentMeshRenderer* mesh = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		if (mesh && mesh->Bounds(pose, box))
			bounds.Enclose(box);
		for (GameObject* child : object->children)
			Enclose(child, bounds);
	}

	void Collect(GameObject* object, std::vector<GameObject*>& targets)
	{
		if (!object->parent || EditorProperties::Instance()->hierarchy.Hidden(object))
			return;
		if (object->GetComponent(TRANSFORM))
		{
			targets.push_back(object);
			return;
		}
		for (GameObject* child : object->children)
			Collect(child, targets);
	}
}

bool SceneTransform::Dragging() const
{
	return dragging;
}

bool SceneTransform::Prepare(const SceneSettings& settings, const std::vector<GameObject*>& objects)
{
	initial.clear();
	AABB bounds;
	bounds.SetNegativeInfinity();
	GameObject* active = SceneProperties::Instance()->GetSelectedGO();
	size_t primary = 0;
	for (GameObject* object : objects)
	{
		ComponentTransform* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
		ComponentTransform* parent = object->parent->GetComponent<ComponentTransform>(TRANSFORM);
		float4x4 matrix = parent ? parent->GetWorldMatrix().Transposed() : float4x4::identity;
		if (!matrix.IsFinite() || fabsf(matrix.Determinant3()) < 1e-8f)
			return false;
		const float3 world = matrix.TransformPos(transform->position);
		if (settings.center)
		{
			AABB geometry;
			geometry.SetNegativeInfinity();
			Enclose(object, geometry);
			if (geometry.IsFinite())
				bounds.Enclose(geometry);
			else
				bounds.Enclose(world);
		}
		if (active == object)
			primary = initial.size();
		initial.push_back({object->uuid, transform->position, transform->rotation, transform->localScale, world, transform->GetWorldRotation(),
			parent ? parent->GetWorldRotation() : Quat::identity, matrix.Inverted()});
	}
	const SceneTransform::Pose& target = initial[primary];
	origin = position = settings.center ? bounds.CenterPoint() : target.world;
	basis = Quat::identity;
	if (settings.space == SceneSpace::Grid)
		basis = settings.grid.Rotation();
	if (settings.space == SceneSpace::Local || settings.operation == ImGuizmo::SCALE)
		basis = target.rotation;
	rotation = basis;
	scale = initialScale = target.scale;
	cancelled = false;
	return true;
}

void SceneTransform::Apply(const SceneSettings& settings, const std::vector<GameObject*>& objects, bool restore)
{
	const Quat turn = (rotation * basis.Inverted()).Normalized();
	const Quat localTurn = (basis.Inverted() * rotation).Normalized();
	float3 ratio = float3::one;
	for (int axis = 0; axis < 3; ++axis)
	{
		if (fabsf(initialScale[axis]) > 1e-6f)
			ratio[axis] = scale[axis] / initialScale[axis];
	}
	for (size_t i = 0; i < objects.size(); ++i)
	{
		ComponentTransform* transform = objects[i]->GetComponent<ComponentTransform>(TRANSFORM);
		const SceneTransform::Pose& pose = initial[i];
		if (restore)
		{
			transform->position = pose.position;
			transform->rotation = pose.angles;
			transform->localScale = pose.scale;
			continue;
		}
		const float3 offset = pose.world - origin;
		float3 world = pose.world;
		if (settings.operation == ImGuizmo::TRANSLATE)
		{
			world += position - origin;
		}
		else if (settings.operation == ImGuizmo::ROTATE)
		{
			Quat result = turn * pose.rotation;
			if (settings.center)
				world = origin + turn.Transform(offset);
			else if (settings.space == SceneSpace::Local)
				result = pose.rotation * localTurn;
			transform->rotation = MathGeoLibUtilities::ToEulerDegrees((pose.parentRotation.Inverted() * result).Normalized());
		}
		else if (settings.operation == ImGuizmo::SCALE)
		{
			if (settings.center)
				world = origin + basis.Transform(basis.Inverted().Transform(offset).Mul(ratio));
			transform->localScale = pose.scale + (scale - initialScale);
		}
		if (settings.operation == ImGuizmo::TRANSLATE || settings.center)
		{
			transform->position = pose.inverseParent.TransformPos(world);
		}
	}
	if (!GameTime::IsStopped())
		Physics::Invalidate();
}

void SceneTransform::Draw(const SceneSettings& settings, uint64_t generation)
{
	bool continuing = dragging && generation == scene;
	dragging = false;
	std::vector<GameObject*> objects;
	for (GameObject* object : EditorHierarchy::Selection(true))
	{
		if (EditorProperties::Instance()->hierarchy.Protected(object))
			return;
		Collect(object, objects);
	}
	if (objects.empty())
		return;
	Gizmos::Reset();
	const char* id = "##SceneSelection";
	Gizmos::Detail::Viewport& view = Gizmos::Detail::view;
	const unsigned int handle = Gizmos::Detail::ControlID(id);
	continuing = continuing && view.active == handle && initial.size() == objects.size();
	if (continuing)
	{
		for (size_t i = 0; i < objects.size(); ++i)
		{
			if (objects[i]->uuid != initial[i].id)
				return;
		}
	}
	else if (!Prepare(settings, objects))
		return;
	scene = generation;
	const float3 oldPosition = position;
	const Quat oldRotation = rotation;
	const float3 oldScale = scale;
	if (settings.operation == ImGuizmo::TRANSLATE)
		position = Gizmos::PositionHandle(position, basis, id);
	else if (settings.operation == ImGuizmo::ROTATE)
		rotation = Gizmos::RotationHandle(rotation, origin, id);
	else if (settings.operation == ImGuizmo::SCALE)
		scale = Gizmos::ScaleHandle(scale, origin, basis, id);
	if (view.active != handle)
		return;
	dragging = ImGui::IsMouseDown(ImGuiMouseButton_Left);
	if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		cancelled = true;
	if (cancelled)
	{
		Apply(settings, objects, true);
		return;
	}
	if (oldPosition.Equals(position, 1e-7f) && oldRotation.Equals(rotation, 1e-7f) && oldScale.Equals(scale, 1e-7f))
		return;
	if (position.IsFinite() && rotation.IsFinite() && scale.IsFinite())
		Apply(settings, objects, false);
}
