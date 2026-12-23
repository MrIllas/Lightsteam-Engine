#pragma once
#include "Component.h"

#include "MathGeoLib/include/Math/Quat.h"

// World axes that a body cannot move along or turn around.
namespace RigidbodyLocks
{
	enum : int
	{
		PositionX = 1,
		PositionY = 2,
		PositionZ = 4,
		RotationX = 8,
		RotationY = 16,
		RotationZ = 32,
		All = 63
	};
}

// The settings that scenes, scripts, the Inspector and Ember share.
struct RigidbodySettings
{
	// Kilograms.
	float mass = 1;
	float linearDamping = 0;
	float angularDamping = 0.05f;
	bool useGravity = true;
	bool isKinematic = false;
	bool interpolate = true;
	// Sweeps fast bodies so they cannot pass through thin colliders.
	bool continuous = false;
	int constraints = 0;

	nlohmann::ordered_json Save() const;
	// Rejects unknown names and invalid values without changing anything.
	void Set(const std::string& name, const nlohmann::ordered_json& value);
	void Load(const nlohmann::ordered_json& data);
	bool operator==(const RigidbodySettings& other) const = default;
};

// Motion that scripts share with the physics world. It is never saved.
struct RigidbodyMotion
{
	// Metres and radians per second.
	float3 velocity = {0, 0, 0}, angularVelocity = {0, 0, 0};
	// The centre of mass relative to the body, which the physics world fills in.
	float3 centerOfMass = {0, 0, 0};
	bool velocityChanged = false;
	bool sleeping = false, sleepChanged = false;

	// Requests for the next physics step.
	float3 force = {0, 0, 0}, torque = {0, 0, 0}, angularAcceleration = {0, 0, 0};
	float3 impulse = {0, 0, 0}, angularImpulse = {0, 0, 0};
	bool moves = false, turns = false;
	float3 targetPosition = {0, 0, 0};
	Quat targetRotation = Quat::identity;

	void ClearRequests();
};

class ComponentRigidbody final : public Component
{
public:
	ComponentRigidbody(GameObject* owner, std::string uuid);

	void UpdateGUI() override;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	RigidbodySettings settings;
	RigidbodyMotion motion;
};
