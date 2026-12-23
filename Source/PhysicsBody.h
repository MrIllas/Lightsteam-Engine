#pragma once
#include "ComponentColliders.h"
#include "ComponentRigidbody.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>
#include <Jolt/Physics/Collision/Shape/CompoundShape.h>

#include <cstdint>
#include <string>
#include <vector>

struct PhysicsBody;

// The names that contact events report. They outlive the collider so its last events can still name it.
struct PhysicsColliderIdentity
{
	uint32_t key = 0;
	std::string objectId, instanceId, shape;
	// The object with the Rigidbody or Character Controller. Empty for a static collider.
	std::string bodyId;
	// Null after the collider left the world.
	PhysicsBody* body = nullptr;
	unsigned generation = 0;
};

// One collider placed inside its body, without the body's own position and rotation.
struct PhysicsCollider
{
	GameObject* object = nullptr;
	PhysicsColliderIdentity* identity = nullptr;
	ColliderSettings settings;
	const Meshe* mesh = nullptr;
	int layer = 0;
	// Position in the scene, which decides between equally distant query hits.
	size_t order = 0;
	float3 position = {0, 0, 0}, scale = {1, 1, 1};
	Quat rotation = Quat::identity;
};

struct PhysicsPose
{
	float3 position = {0, 0, 0};
	Quat rotation = Quat::identity;

	bool operator==(const PhysicsPose& other) const;
};

// The transform values that the physics world saw or wrote last. A difference means that something else moved the object.
struct PhysicsTransformState
{
	float3 position = {0, 0, 0}, rotation = {0, 0, 0};
	float4x4 parent = float4x4::identity;
};

enum class PhysicsBodyKind
{
	Static,
	Kinematic,
	Dynamic
};

struct PhysicsBody
{
	GameObject* object = nullptr;
	std::string objectId;
	// Null for static colliders and for the colliders of a character.
	ComponentRigidbody* rigidbody = nullptr;
	// Character bodies follow their object instead of the simulation.
	bool character = false;
	PhysicsBodyKind kind = PhysicsBodyKind::Static;
	RigidbodySettings settings;
	float3 scale = {1, 1, 1};
	std::vector<PhysicsCollider> colliders;

	JPH::BodyID id;
	// Null while the body has fewer than two colliders.
	const JPH::CompoundShape* compound = nullptr;
	const JPH::Shape* shape = nullptr;

	PhysicsPose pose, previous;
	PhysicsTransformState seen;
	// False while the object shows a pose between two steps.
	bool exact = true;
	bool activeBeforeStep = false;
	// A script moved this kinematic body during the last step.
	bool driven = false;

	unsigned generation = 0;
	size_t cursor = 0;
	bool changed = true, teleported = false;

	const PhysicsCollider* FindCollider(const JPH::SubShapeID& id) const;
};
