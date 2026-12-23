#pragma once
#include "PhysicsBody.h"
#include "ScriptAPI.h"

#include <Jolt/Physics/Collision/ContactListener.h>

#include <map>
#include <mutex>
#include <unordered_map>
#include <vector>

// Collects the contacts of a step and turns them into Enter, Stay and Exit events between pairs of colliders.
class PhysicsContacts final : public JPH::ContactListener
{
public:
	// The settings of the step that is about to run. Impulses cost extra, so they are optional.
	void BeginStep(float delta, bool impulses);
	// Contacts of a character, which Jolt simulates outside of the solver. The normal points away from the character.
	void AddCharacterContact(const PhysicsCollider& character, const PhysicsCollider& other, const float3& point, const float3& normal,
		const float3& relativeVelocity);
	// Valid until the next step.
	const std::vector<Scripts::ContactEvent>& EndStep();
	const std::vector<Scripts::ContactPoint>& GetPoints() const { return points; }

	// Each collider keeps one identity for as long as events can mention it.
	PhysicsColliderIdentity* FindIdentity(const std::string& instanceId);
	void ReleaseUnused(unsigned generation);

private:
	struct Point
	{
		float3 position, normal;
		float separation;
	};

	struct Touch
	{
		uint64_t pair;
		uint32_t firstPart, secondPart;
		bool trigger, firm, character;
		int count;
		Point points[4];
		float3 impulse, relativeVelocity;
	};

	struct Pair
	{
		PhysicsColliderIdentity *first, *second;
		bool trigger = false, touched = false, character = false;
	};

	void OnContactAdded(const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold, JPH::ContactSettings& settings) override;
	void OnContactPersisted(const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold, JPH::ContactSettings& settings) override;
	void Collect(const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold, JPH::ContactSettings& settings);

	void MergeTouches();
	void AddEvent(const Pair& pair, int phase, const Touch* first, const Touch* last);
	bool HasEnded(const Pair& pair) const;

	float delta = 0;
	bool impulses = false;
	std::mutex mutex;
	std::vector<Touch> touches;
	// Ordered, so events always arrive in the same order.
	std::map<uint64_t, Pair> pairs;
	std::vector<Scripts::ContactEvent> events;
	std::vector<Scripts::ContactPoint> points;

	uint32_t lastKey = 0;
	std::unordered_map<std::string, PhysicsColliderIdentity> identities;
	std::unordered_map<uint32_t, PhysicsColliderIdentity*> byKey;
};
