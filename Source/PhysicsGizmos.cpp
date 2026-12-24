#include "PhysicsGizmos.h"
#include "SceneSettings.h"
#include "ComponentCharacterController.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "Gizmos/Gizmos.h"
#include "MeshRenderer.h"
#include "ModuleScene.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
	const float4 colliderColor(0.45f, 1, 0.45f, 1);
	const float4 triggerColor(0.35f, 0.85f, 1, 1);
	const float4 jointColor(1, 0.65f, 0.2f, 1);
	constexpr size_t maxTriangles = 5000;

	// Colliders keep their own size rules, so only the position and rotation go into the gizmo matrix.
	struct Place
	{
		explicit Place(ComponentTransform& transform) : world(transform.GetWorldMatrix().Transposed()), rotation(transform.GetWorldRotation())
		{
			for (int i = 0; i < 3; ++i)
			{
				scale[i] = world.Col3(i).Length();
			}
		}

		float4x4 world;
		Quat rotation;
		float3 scale;
	};

	void DrawCapsule(int axis, float radius, float height)
	{
		float3 up = float3::zero, side = float3::zero, front = float3::zero;
		up[axis] = side[(axis + 1) % 3] = front[(axis + 2) % 3] = 1;
		const float3 top = up * (std::max)(height * 0.5f - radius, 0.f);
		for (float end : {1.f, -1.f})
		{
			const float3 center = top * end;
			Gizmos::DrawArc(center, up, side, 360, radius);
			Gizmos::DrawArc(center, front, side, -180 * end, radius);
			Gizmos::DrawArc(center, side, front, 180 * end, radius);
		}
		for (const float3& edge : {side, side * -1, front, front * -1})
		{
			Gizmos::DrawLine(edge * radius + top, edge * radius - top);
		}
	}

	void DrawMesh(GameObject* object, const float4x4& world)
	{
		const auto* mesh = ComponentColliders::MeshOf(object);
		if (!mesh) return;
		Gizmos::matrix = world;
		if (mesh->indices.size() / 3 > maxTriangles)
		{
			Gizmos::DrawWireCube(mesh->localAABB.CenterPoint(), mesh->localAABB.Size());
			return;
		}
		for (size_t i = 0; i + 2 < mesh->indices.size(); i += 3)
		{
			for (int corner = 0; corner < 3; ++corner)
			{
				const auto from = mesh->indices[i + corner], to = mesh->indices[i + (corner + 1) % 3];
				if (from < mesh->vertices.size() && to < mesh->vertices.size()) Gizmos::DrawLine(mesh->vertices[from].position, mesh->vertices[to].position);
			}
		}
	}

	void DrawCollider(GameObject* object, const Place& place, const ColliderSettings& collider, float opacity)
	{
		Gizmos::color = collider.trigger ? triggerColor : colliderColor;
		Gizmos::color.w = opacity * (collider.enabled ? 1.f : 0.3f);
		if (collider.shape == "MeshCollider")
		{
			DrawMesh(object, place.world);
			return;
		}
		Gizmos::matrix = float4x4(place.rotation, place.world.TransformPos(collider.center));
		const float3& scale = place.scale;
		if (collider.shape == "BoxCollider")
		{
			Gizmos::DrawWireCube(float3::zero, {collider.size.x * scale.x, collider.size.y * scale.y, collider.size.z * scale.z});
			return;
		}
		if (collider.shape == "SphereCollider")
		{
			Gizmos::DrawWireSphere(float3::zero, collider.radius * scale.MaxElement());
			return;
		}
		const int axis = collider.direction;
		DrawCapsule(axis, collider.radius * (std::max)(scale[(axis + 1) % 3], scale[(axis + 2) % 3]), collider.height * scale[axis]);
	}

	void DrawCharacter(const Place& place, const ComponentCharacterController& character, float opacity)
	{
		Gizmos::color = colliderColor;
		Gizmos::color.w = opacity * (character.active ? 1.f : 0.3f);
		// The capsule stands upright however its object turns.
		Gizmos::matrix = float4x4(Quat::identity, place.world.TransformPos(character.settings.center));
		DrawCapsule(1, character.settings.radius * (std::max)(place.scale.x, place.scale.z), character.settings.height * place.scale.y);
	}

	GameObject* FindObject(GameObject* object, const std::string& id)
	{
		if (object->uuid == id) return object;
		for (auto* child : object->children)
		{
			if (auto* found = FindObject(child, id)) return found;
		}
		return nullptr;
	}

	void DrawHinge(const JointSettings& joint, const float3& anchor, const float3& axis, const float3& side, float size)
	{
		if (!joint.useLimits)
		{
			Gizmos::DrawArc(anchor, axis, side, 360, size);
			return;
		}
		for (float angle : {joint.minLimit, joint.maxLimit})
		{
			Gizmos::DrawArc(anchor, axis, side, angle, size);
			Gizmos::DrawLine(anchor, anchor + Quat::RotateAxisAngle(axis, DegToRad(angle)).Transform(side) * size);
		}
	}

	void DrawCone(const JointSettings& joint, const float3& anchor, const float3& axis, const float3& side, float size)
	{
		if (!joint.useLimits)
		{
			Gizmos::DrawWireSphere(anchor, size * 0.5f);
			return;
		}
		const float angle = DegToRad(joint.maxLimit);
		const float3 center = anchor + axis * (size * std::cos(angle)), edge = side * (size * std::sin(angle));
		const float3 other = axis.Cross(edge);
		Gizmos::DrawArc(center, axis, side, 360, size * std::sin(angle));
		for (const float3& point : {edge, edge * -1, other, other * -1})
		{
			Gizmos::DrawLine(anchor, center + point);
		}
	}

	void DrawJoint(GameObject* object, const Place& place, const JointSettings& joint, float opacity)
	{
		constexpr float size = 0.5f, mark = 0.05f;
		Gizmos::color = jointColor;
		Gizmos::color.w = opacity * (joint.enabled ? 1.f : 0.3f);
		const float3 anchor = place.world.TransformPos(joint.anchor);
		Gizmos::DrawWireCube(anchor, {mark, mark, mark});

		auto* target = joint.connected.empty() ? nullptr : FindObject(SceneProperties::Instance()->root, joint.connected);
		auto* targetTransform = target ? target->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
		const float4x4 connected = targetTransform ? targetTransform->GetWorldMatrix().Transposed() : float4x4::identity;
		if (joint.shape == "DistanceJoint") Gizmos::DrawLine(anchor, connected.TransformPos(joint.connectedAnchor));
		else if (targetTransform) Gizmos::DrawLine(anchor, connected.TranslatePart());
		if (!joint.HasAxis()) return;

		float3 axis = place.world.TransformDir(joint.axis);
		if (axis.LengthSq() < 1e-12f) return;
		axis.Normalize();
		const float3 side = axis.Perpendicular();
		if (joint.shape == "SliderJoint")
		{
			const float from = joint.useLimits ? joint.minLimit : -size, to = joint.useLimits ? joint.maxLimit : size;
			Gizmos::DrawLine(anchor + axis * from, anchor + axis * to);
			return;
		}
		Gizmos::DrawLine(anchor, anchor + axis * size);
		if (joint.shape == "HingeJoint") DrawHinge(joint, anchor, axis, side, size);
		else DrawCone(joint, anchor, axis, side, size);
	}
}

void PhysicsGizmos::DrawColliders(GameObject* object, const SceneSettings& settings, float opacity)
{
	auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
	auto* colliders = object->GetComponent<ComponentColliders>(COLLIDERS);
	auto* character = object->GetComponent<ComponentCharacterController>(CHARACTER_CONTROLLER);
	if (!transform || (!colliders && !character)) return;
	const float4x4 matrix = std::exchange(Gizmos::matrix, float4x4::identity);
	const float4 color = Gizmos::color;
	const Place place(*transform);
	if (colliders)
	{
		for (auto& collider : colliders->entries)
		{
			if ((!collider.enabled || !colliders->active) && !object->selected) continue;
			if (!settings.layers.at(collider.shape).Visible(object->selected)) continue;
			DrawCollider(object, place, collider, colliders->active ? opacity : opacity * .3f);
		}
	}
	if (character && (character->active || object->selected) && settings.layers.at("CharacterController").Visible(object->selected))
	{
		DrawCharacter(place, *character, opacity);
	}
	Gizmos::matrix = matrix;
	Gizmos::color = color;
}

void PhysicsGizmos::DrawJoints(GameObject* object, const SceneSettings& settings, float opacity)
{
	auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
	auto* joints = object->GetComponent<ComponentJoints>(JOINTS);
	if (!transform || !joints) return;
	const float4x4 matrix = std::exchange(Gizmos::matrix, float4x4::identity);
	const float4 color = Gizmos::color;
	const Place place(*transform);
	for (auto& joint : joints->entries)
	{
		if ((!joint.enabled || !joints->active) && !object->selected) continue;
		if (!settings.layers.at(joint.shape).Visible(object->selected)) continue;
		DrawJoint(object, place, joint, joints->active ? opacity : opacity * .3f);
	}
	Gizmos::matrix = matrix;
	Gizmos::color = color;
}
