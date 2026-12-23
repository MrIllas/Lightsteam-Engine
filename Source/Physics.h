#pragma once
#include "ScriptAPI.h"

#include "MathGeoLib/include/Math/float3.h"

#include <array>
#include <vector>

class ComponentCharacterController;
class ComponentRigidbody;
class GameObject;
struct GameConfig;
struct Meshe;

// The entry point to the physics world. The world belongs to the running scene and appears on first use.
namespace Physics
{
	struct Settings
	{
		// Metres per second squared.
		float3 gravity = {0, -9.81f, 0};
		// One bit per layer that the layer passes through.
		std::array<unsigned, 32> ignored{};
	};

	const Settings& GetSettings();
	// Takes the project's settings. Scripts change a copy that lasts until the next call.
	void Configure(const GameConfig& config);
	void SetGravity(const float3& gravity);
	void IgnoreLayers(int first, int second, bool ignore);

	// The scene changed, so the next step or query must look at it again.
	void Invalidate();
	// Releases the world. Call this before the scene's objects are deleted.
	void Clear();

	// Returns how many fixed steps this frame needs. A tick always runs exactly one.
	int BeginFrame(GameObject* root, double delta, bool tick);
	Scripts::StepResult Simulate(GameObject* root, bool impulses);
	void Interpolate(GameObject* root);

	int Cast(GameObject* root, const Scripts::RayQuery& query, const Scripts::RayResult** results);
	int Cast(GameObject* root, const Scripts::ShapeQuery& query, const Scripts::RayResult** results);

	// Returns 0 when the object has no component for the action.
	int Control(GameObject* root, GameObject* object, Scripts::BodyAction action, float* values);
	void MoveCharacter(GameObject* root, ComponentCharacterController& character, const float3& displacement, float delta);
}
