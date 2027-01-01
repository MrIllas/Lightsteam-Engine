#include "PhysicsContacts.h"
#include "Tools/JoltUtilities.h"

#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>

#include <algorithm>
#include <cmath>

using JoltUtilities::FromJolt;

namespace
{
	constexpr float restitutionSpeed = 1;

	uint64_t PairKey(uint32_t first, uint32_t second)
	{
		return (uint64_t(first) << 32) | second;
	}

	void Store(float (&target)[3], const float3& value)
	{
		target[0] = value.x;
		target[1] = value.y;
		target[2] = value.z;
	}
}

void PhysicsContacts::BeginStep(float stepDelta, bool collectImpulses)
{
	delta = stepDelta;
	impulses = collectImpulses;
}

PhysicsColliderIdentity* PhysicsContacts::FindIdentity(const std::string& instanceId)
{
	PhysicsColliderIdentity& identity = identities[instanceId];
	if (!identity.key)
	{
		identity.key = ++lastKey;
		identity.instanceId = instanceId;
		byKey[identity.key] = &identity;
	}
	return &identity;
}

void PhysicsContacts::ReleaseUnused(unsigned generation)
{
	std::unordered_map<uint32_t, bool> touching;
	for (std::pair<const uint64_t, PhysicsContacts::Pair>& keyEntry : pairs)
	{
		const uint64_t& key = keyEntry.first;
		PhysicsContacts::Pair& pair = keyEntry.second;
		touching[pair.first->key] = true;
		touching[pair.second->key] = true;
	}
	for (std::unordered_map<std::string, PhysicsColliderIdentity>::iterator it = identities.begin(); it != identities.end();)
	{
		PhysicsColliderIdentity& identity = it->second;
		if (identity.generation != generation)
			identity.body = nullptr;
		// The pairs still need the names for their last event.
		if (identity.body || touching.contains(identity.key))
		{
			++it;
			continue;
		}
		byKey.erase(identity.key);
		it = identities.erase(it);
	}
}

void PhysicsContacts::OnContactAdded(
	const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold, JPH::ContactSettings& settings)
{
	Collect(first, second, manifold, settings);
}

void PhysicsContacts::OnContactPersisted(
	const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold, JPH::ContactSettings& settings)
{
	Collect(first, second, manifold, settings);
}

// Jolt calls this from several threads during a step.
void PhysicsContacts::Collect(
	const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold, JPH::ContactSettings& settings)
{
	const PhysicsCollider* a = reinterpret_cast<const PhysicsBody*>(first.GetUserData())->FindCollider(manifold.mSubShapeID1);
	const PhysicsCollider* b = reinterpret_cast<const PhysicsBody*>(second.GetUserData())->FindCollider(manifold.mSubShapeID2);
	if (!a || !b)
		return;

	const bool trigger = a->settings.trigger || b->settings.trigger;
	settings.mIsSensor = trigger;
	settings.mCombinedFriction = std::sqrt(a->settings.friction * b->settings.friction);
	settings.mCombinedRestitution = std::max(a->settings.bounciness, b->settings.bounciness);

	Touch touch{};
	touch.trigger = trigger;
	touch.count = std::min(int(manifold.mRelativeContactPointsOn1.size()), 4);
	const float3 normal = FromJolt(manifold.mWorldSpaceNormal);
	float approach = 0;
	for (int i = 0; i < touch.count; ++i)
	{
		const JPH::Vec3 point = manifold.GetWorldSpaceContactPointOn2(i);
		const JPH::Vec3 speed = second.GetPointVelocity(point) - first.GetPointVelocity(point);
		approach = std::max(approach, -speed.Dot(manifold.mWorldSpaceNormal));
		touch.points[i] = {FromJolt(point), normal, -manifold.mPenetrationDepth};
	}
	// Jolt also reports bodies that are close without touching. Only count those that meet during this step.
	touch.firm = trigger || manifold.mPenetrationDepth >= -approach * delta - 1e-5f;
	touch.relativeVelocity = FromJolt(second.GetLinearVelocity() - first.GetLinearVelocity());
	if (impulses && !trigger)
	{
		JPH::CollisionEstimationResult estimate;
		JPH::EstimateCollisionResponse(first, second, manifold, estimate, settings, restitutionSpeed, 5);
		float strength = 0;
		for (float value : estimate.mContactImpulse)
		{
			strength += value;
		}
		touch.impulse = normal * strength + FromJolt(estimate.mFrictionImpulse);
	}

	touch.pair = PairKey(a->identity->key, b->identity->key);
	touch.firstPart = manifold.mSubShapeID1.GetValue();
	touch.secondPart = manifold.mSubShapeID2.GetValue();
	if (a->identity->key > b->identity->key)
	{
		touch.pair = PairKey(b->identity->key, a->identity->key);
		std::swap(touch.firstPart, touch.secondPart);
		touch.impulse = -touch.impulse;
		touch.relativeVelocity = -touch.relativeVelocity;
		for (PhysicsContacts::Point& point : touch.points)
		{
			point.normal = -point.normal;
		}
	}
	std::lock_guard lock(mutex);
	touches.push_back(touch);
}

void PhysicsContacts::AddCharacterContact(
	const PhysicsCollider& character, const PhysicsCollider& other, const float3& point, const float3& normal, const float3& relativeVelocity)
{
	const bool swap = character.identity->key > other.identity->key;
	const float sign = swap ? -1.f : 1.f;
	Touch touch{};
	touch.pair = swap ? PairKey(other.identity->key, character.identity->key) : PairKey(character.identity->key, other.identity->key);
	touch.firm = touch.character = true;
	touch.count = 1;
	touch.points[0] = {point, normal * sign, 0};
	touch.relativeVelocity = relativeVelocity * sign;
	touches.push_back(touch);
}

bool PhysicsContacts::HasEnded(const Pair& pair) const
{
	const PhysicsBody* first = pair.first->body;
	const PhysicsBody* second = pair.second->body;
	if (!first || !second)
		return true;
	// Sleeping bodies keep touching without reporting it. Characters report every step.
	return pair.character || first->activeBeforeStep || second->activeBeforeStep;
}

void PhysicsContacts::AddEvent(const Pair& pair, int phase, const Touch* first, const Touch* last)
{
	Scripts::ContactEvent& event = events.emplace_back();
	event.phase = phase;
	event.trigger = pair.trigger;
	event.firstPoint = int(points.size());
	const PhysicsColliderIdentity* sides[] = {pair.first, pair.second};
	for (int i = 0; i < 2; ++i)
	{
		event.object[i] = sides[i]->objectId.c_str();
		event.collider[i] = sides[i]->instanceId.c_str();
		event.shape[i] = sides[i]->shape.c_str();
		event.body[i] = sides[i]->bodyId.c_str();
	}
	float3 impulse = float3::zero;
	for (const PhysicsContacts::Touch* touch = first; touch != last; ++touch)
	{
		impulse += touch->impulse;
		if (pair.trigger)
			continue;
		for (int i = 0; i < touch->count; ++i)
		{
			Scripts::ContactPoint& point = points.emplace_back();
			Store(point.position, touch->points[i].position);
			Store(point.normal, touch->points[i].normal);
			point.separation = touch->points[i].separation;
		}
	}
	event.pointCount = int(points.size()) - event.firstPoint;
	Store(event.impulse, impulse);
	if (first != last)
		Store(event.relativeVelocity, first->relativeVelocity);
}

void PhysicsContacts::MergeTouches()
{
	std::ranges::sort(touches, [](const Touch& a, const Touch& b)
	{
		if (a.pair != b.pair)
			return a.pair < b.pair;
		if (a.firstPart != b.firstPart)
			return a.firstPart < b.firstPart;
		return a.secondPart < b.secondPart;
	});
	for (size_t first = 0, last = 0; first < touches.size(); first = last)
	{
		const uint64_t key = touches[first].pair;
		bool firm = false;
		bool character = false;
		for (last = first; last < touches.size() && touches[last].pair == key; ++last)
		{
			firm = firm || touches[last].firm;
			character = character || touches[last].character;
		}
		std::map<uint64_t, PhysicsContacts::Pair>::iterator it = pairs.find(key);
		if (it == pairs.end() && !firm)
			continue;

		const bool trigger = touches[first].trigger;
		const Touch* begin = touches.data() + first;
		const Touch* end = touches.data() + last;
		int phase = Scripts::ContactStay;
		if (it != pairs.end() && it->second.trigger != trigger)
		{
			AddEvent(it->second, Scripts::ContactExit, end, end);
			pairs.erase(it);
			it = pairs.end();
		}
		if (it == pairs.end())
		{
			phase = Scripts::ContactEnter;
			it = pairs.emplace(key, Pair{byKey.at(uint32_t(key >> 32)), byKey.at(uint32_t(key)), trigger}).first;
		}
		it->second.touched = true;
		it->second.character = character;
		AddEvent(it->second, phase, begin, end);
	}
}

const std::vector<Scripts::ContactEvent>& PhysicsContacts::EndStep()
{
	events.clear();
	points.clear();
	MergeTouches();
	touches.clear();
	for (std::map<uint64_t, PhysicsContacts::Pair>::iterator it = pairs.begin(); it != pairs.end();)
	{
		PhysicsContacts::Pair& pair = it->second;
		const bool ended = !pair.touched && HasEnded(pair);
		pair.touched = false;
		if (ended)
		{
			AddEvent(pair, Scripts::ContactExit, nullptr, nullptr);
			it = pairs.erase(it);
		}
		else
			++it;
	}
	return events;
}

const std::vector<Scripts::ContactPoint>& PhysicsContacts::GetPoints() const
{
	return points;
}
