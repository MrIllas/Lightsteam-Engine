#pragma once
#include "ComponentJoints.h"
#include "PhysicsBody.h"

#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Constraints/TwoBodyConstraint.h>

#include <map>
#include <set>
#include <string>
#include <utility>

class PhysicsWorld;

// Stops the two bodies of a joint from colliding with each other.
class PhysicsJointFilter final : public JPH::GroupFilter
{
public:
	bool CanCollide(const JPH::CollisionGroup& first, const JPH::CollisionGroup& second) const override;

	std::set<std::pair<JPH::uint32, JPH::uint32>> pairs;
};

// Creates a Jolt constraint for every usable joint in the scene.
class PhysicsJoints
{
public:
	explicit PhysicsJoints(PhysicsWorld& world);
	~PhysicsJoints();

	// Call once for each object with joints while the scene is visited, then Finish.
	void Track(GameObject* object, ComponentJoints& group, unsigned generation);
	void Finish(unsigned generation);
	// Bodies are about to be destroyed or recreated.
	void Release(const PhysicsBody& body);
	// Disables the joints that carried more than their break force. Returns true when one broke.
	bool Break(float delta);

private:
	// A point and two axes relative to a body.
	struct Frame
	{
		JPH::Vec3 position = JPH::Vec3::sZero(), axis = JPH::Vec3::sAxisX(), normal = JPH::Vec3::sAxisY();
	};

	struct Joint
	{
		GameObject* object = nullptr;
		JointSettings settings;
		// Null for the world.
		GameObject* target = nullptr;
		Frame own, connected;
		const PhysicsBody *body = nullptr, *targetBody = nullptr;
		JPH::Ref<JPH::TwoBodyConstraint> constraint;
		unsigned generation = 0;
		bool placed = false;
	};

	void Place(Joint& joint, const PhysicsBody& body, const PhysicsBody* target);
	void Create(Joint& joint);
	void Destroy(Joint& joint);
	void UpdateFilter();
	static float Force(const Joint& joint, float delta);

	PhysicsWorld& world;
	JPH::Ref<PhysicsJointFilter> filter;
	bool filterChanged = false;
	std::map<std::string, Joint> joints;
};
