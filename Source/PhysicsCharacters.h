#pragma once
#include "ComponentCharacterController.h"
#include "PhysicsBody.h"

#include <Jolt/Physics/Character/CharacterVirtual.h>

class PhysicsWorld;

// Moves one character controller. The capsule's own body lets queries and other bodies see it.
struct PhysicsCharacter
{
	ComponentCharacterController* component = nullptr;
	PhysicsBody body;
	// From the object's position to the middle of the capsule.
	float3 offset = {0, 0, 0};
	float radius = 0, height = 0, step = 0;
	// The size of the current controller's shape.
	float shapeRadius = 0, shapeHeight = 0;
	JPH::Ref<JPH::CharacterVirtual> controller;

	// Applies the settings after a scene change.
	void Update(PhysicsWorld& world, bool teleported);
	// Slides along what it meets and returns the object's new position.
	float3 Move(PhysicsWorld& world, const float3& displacement, float delta);
	// Finds what the character touches while it stands still.
	void Refresh(PhysicsWorld& world);

private:
	void ReportContacts(PhysicsWorld& world);
};
