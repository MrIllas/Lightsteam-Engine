#include "Physics.h"
#include "ComponentCharacterController.h"
#include "ComponentRigidbody.h"
#include "ComponentTransform.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "MeshQueries.h"
#include "PhysicsCasts.h"
#include "PhysicsWorld.h"

#include <algorithm>
#include <memory>

namespace
{
	constexpr float fixedStep = 1.f / 60;
	constexpr int maxSteps = 8;

	Physics::Settings settings;
	std::unique_ptr<PhysicsWorld> world;
	// Time that no fixed step has used yet.
	double leftover = 0;
	double blend = 1;

	PhysicsWorld& FindWorld(GameObject* root)
	{
		if (world && world->GetRoot() != root) world.reset();
		if (!world) world = std::make_unique<PhysicsWorld>(root);
		return *world;
	}

	bool Read(float* values, const float3& value)
	{
		values[0] = value.x;
		values[1] = value.y;
		values[2] = value.z;
		return true;
	}

	// The body's centre of mass in the world. Bodies that are not simulated yet use their object's position.
	float3 FindCenterOfMass(GameObject* root, GameObject* object, const RigidbodyMotion& motion)
	{
		auto& current = FindWorld(root);
		current.Sync();
		if (const auto* body = current.FindBody(object)) return body->pose.position + body->pose.rotation.Transform(motion.centerOfMass);
		return object->GetComponent<ComponentTransform>(TRANSFORM)->GetWorldMatrix().Transposed().TranslatePart();
	}

	// Force modes: force, acceleration, impulse and velocity change.
	void AddForce(ComponentRigidbody& body, const float3& value, int mode)
	{
		auto& motion = body.motion;
		const float mass = body.settings.mass;
		switch (mode)
		{
			case 0: motion.force += value; break;
			case 1: motion.force += value * mass; break;
			case 2: motion.impulse += value; break;
			default: motion.impulse += value * mass; break;
		}
	}

	void AddTorque(ComponentRigidbody& body, const float3& value, int mode)
	{
		auto& motion = body.motion;
		switch (mode)
		{
			case 0: motion.torque += value; break;
			case 1: motion.angularAcceleration += value * DEGTORAD; break;
			case 2: motion.angularImpulse += value; break;
			default:
				motion.angularVelocity += value * DEGTORAD;
				motion.velocityChanged = true;
				break;
		}
	}

	bool ControlCharacter(GameObject* root, GameObject* object, Scripts::BodyAction action, float* values)
	{
		auto* character = object->GetComponent<ComponentCharacterController>(CHARACTER_CONTROLLER);
		if (!character) return false;
		if (action == Scripts::MoveCharacter) Physics::MoveCharacter(root, *character, float3(values), values[3]);
		Read(values, character->velocity);
		values[3] = character->grounded ? 1.f : 0.f;
		return true;
	}
}

const Physics::Settings& Physics::GetSettings()
{
	return settings;
}

void Physics::Configure(const GameConfig& config)
{
	settings = {};
	settings.gravity = {config.gravity[0], config.gravity[1], config.gravity[2]};
	for (auto& [first, second] : config.ignoredCollisions)
	{
		IgnoreLayers(first, second, true);
	}
	if (world) world->ApplySettings();
}

void Physics::SetGravity(const float3& gravity)
{
	settings.gravity = gravity;
	if (world) world->ApplySettings();
}

void Physics::IgnoreLayers(int first, int second, bool ignore)
{
	auto change = [&](int layer, int other)
	{
		const unsigned bit = 1u << other;
		if (ignore) settings.ignored[layer] |= bit;
		else settings.ignored[layer] &= ~bit;
	};
	change(first, second);
	change(second, first);
	if (world) world->ApplySettings();
}

void Physics::Invalidate()
{
	if (world) world->Invalidate();
	MeshQueries::Invalidate();
}

void Physics::Clear()
{
	world.reset();
	leftover = 0;
	MeshQueries::Invalidate();
}

int Physics::BeginFrame(GameObject* root, double delta, bool tick)
{
	int steps = 0;
	if (tick)
	{
		steps = 1;
		blend = 1;
	}
	else
	{
		leftover = std::min(leftover + delta, maxSteps * double(fixedStep));
		while (leftover + 1e-9 >= fixedStep)
		{
			leftover -= fixedStep;
			++steps;
		}
		blend = std::clamp(leftover / fixedStep, 0.0, 1.0);
	}
	if (steps && world) FindWorld(root).RestorePoses();
	return steps;
}

Scripts::StepResult Physics::Simulate(GameObject* root, bool impulses)
{
	return FindWorld(root).Step(fixedStep, impulses);
}

void Physics::Interpolate(GameObject* root)
{
	if (world) FindWorld(root).Interpolate(float(blend));
}

int Physics::Cast(GameObject* root, const Scripts::RayQuery& query, const Scripts::RayResult** results)
{
	if (!root || query.capacity <= 0 || query.target < 0 || query.target > 2) return -1;
	if (query.target != 0) return MeshQueries::Cast(root, query, results);
	thread_local std::vector<Scripts::RayResult> output;
	output.clear();
	const float3 direction(query.direction);
	if (query.distance >= 0 && query.mask && direction.LengthSq() > 0)
	{
		auto& current = FindWorld(root);
		current.Sync();
		PhysicsCasts::Ray(current, query, output);
	}
	*results = output.data();
	return int(output.size());
}

int Physics::Cast(GameObject* root, const Scripts::ShapeQuery& query, const Scripts::RayResult** results)
{
	if (!root || query.capacity <= 0 || query.shape < Scripts::ShapeQuery::Sphere || query.shape > Scripts::ShapeQuery::Capsule) return -1;
	thread_local std::vector<Scripts::RayResult> output;
	output.clear();
	const float3 direction(query.direction);
	const bool moves = query.distance >= 0 && direction.LengthSq() > 0;
	if (query.mask && (!query.moves || moves))
	{
		auto& current = FindWorld(root);
		current.Sync();
		PhysicsCasts::Shape(current, query, output);
	}
	*results = output.data();
	return int(output.size());
}

int Physics::Control(GameObject* root, GameObject* object, Scripts::BodyAction action, float* values)
{
	if (action == Scripts::MoveCharacter || action == Scripts::GetCharacterState) return ControlCharacter(root, object, action, values);
	auto* body = object->GetComponent<ComponentRigidbody>(RIGIDBODY);
	if (!body) return 0;
	auto& motion = body->motion;
	const float3 value(values);
	switch (action)
	{
		case Scripts::GetVelocity: return Read(values, motion.velocity);
		case Scripts::SetVelocity:
			motion.velocity = value;
			motion.velocityChanged = true;
			break;
		case Scripts::GetAngularVelocity: return Read(values, motion.angularVelocity * RADTODEG);
		case Scripts::SetAngularVelocity:
			motion.angularVelocity = value * DEGTORAD;
			motion.velocityChanged = true;
			break;
		case Scripts::AddForce: AddForce(*body, value, int(values[3])); break;
		case Scripts::AddTorque: AddTorque(*body, value, int(values[3])); break;
		case Scripts::AddForceAtPosition:
		{
			const int mode = int(values[6]);
			const float strength = mode == 1 || mode == 3 ? body->settings.mass : 1;
			const float3 turn = (float3(values + 3) - FindCenterOfMass(root, object, motion)).Cross(value * strength);
			AddForce(*body, value, mode);
			if (mode < 2) motion.torque += turn;
			else motion.angularImpulse += turn;
			break;
		}
		case Scripts::MovePosition:
			motion.targetPosition = value;
			motion.moves = true;
			break;
		case Scripts::MoveRotation:
			motion.targetRotation = Quat(values[0], values[1], values[2], values[3]).Normalized();
			motion.turns = true;
			break;
		case Scripts::IsSleeping: values[0] = motion.sleeping ? 1.f : 0.f; break;
		case Scripts::Sleep:
		case Scripts::WakeUp:
			motion.sleeping = action == Scripts::Sleep;
			motion.sleepChanged = true;
			break;
		case Scripts::GetCenterOfMass: return Read(values, FindCenterOfMass(root, object, motion));
		case Scripts::GetPointVelocity:
			return Read(values, motion.velocity + motion.angularVelocity.Cross(value - FindCenterOfMass(root, object, motion)));
		default: return 0;
	}
	return 1;
}

void Physics::MoveCharacter(GameObject* root, ComponentCharacterController& character, const float3& displacement, float delta)
{
	auto& current = FindWorld(root);
	current.Sync();
	auto* controller = current.FindCharacter(character.owner);
	if (!controller || !displacement.IsFinite()) return;
	current.MoveCharacter(*controller, displacement, delta > 0 ? delta : fixedStep);
}
