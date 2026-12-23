#include "PhysicsJoints.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "PhysicsWorld.h"

#include <Jolt/Physics/Constraints/ConeConstraint.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>

#include <algorithm>
#include <cmath>

using JoltUtilities::ToJolt;

namespace
{
	std::pair<JPH::uint32, JPH::uint32> PairOf(JPH::uint32 first, JPH::uint32 second)
	{
		return first < second ? std::pair(first, second) : std::pair(second, first);
	}

	GameObject* FindObject(GameObject* object, const std::string& id)
	{
		if (!object->active) return nullptr;
		if (object->uuid == id) return object;
		for (auto* child : object->children)
		{
			if (auto* found = FindObject(child, id)) return found;
		}
		return nullptr;
	}

	float4x4 WorldMatrix(GameObject* object)
	{
		auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
		return transform ? transform->GetWorldMatrix().Transposed() : float4x4::identity;
	}

	bool SamePlacement(const JointSettings& a, const JointSettings& b)
	{
		auto same = [](const float3& first, const float3& second) { return first.x == second.x && first.y == second.y && first.z == second.z; };
		return a.shape == b.shape && a.connected == b.connected && same(a.anchor, b.anchor) && same(a.connectedAnchor, b.connectedAnchor) && same(a.axis, b.axis);
	}
}

bool PhysicsJointFilter::CanCollide(const JPH::CollisionGroup& first, const JPH::CollisionGroup& second) const
{
	return !pairs.contains(PairOf(first.GetGroupID(), second.GetGroupID()));
}

PhysicsJoints::PhysicsJoints(PhysicsWorld& world) : world(world), filter(new PhysicsJointFilter())
{
}

PhysicsJoints::~PhysicsJoints()
{
	for (auto& [id, joint] : joints)
	{
		Destroy(joint);
	}
}

void PhysicsJoints::Track(GameObject* object, ComponentJoints& group, unsigned generation)
{
	for (auto& entry : group.entries)
	{
		if (!entry.enabled) continue;
		auto& joint = joints[entry.instanceId];
		if (!SamePlacement(joint.settings, entry) || joint.object != object) joint.placed = false;
		if (!(joint.settings == entry) || !joint.placed)
		{
			Destroy(joint);
			joint.settings = entry;
		}
		joint.object = object;
		joint.generation = generation;
	}
}

void PhysicsJoints::Finish(unsigned generation)
{
	for (auto it = joints.begin(); it != joints.end();)
	{
		auto& joint = it->second;
		if (joint.generation != generation)
		{
			Destroy(joint);
			it = joints.erase(it);
			continue;
		}
		if (!joint.constraint) Create(joint);
		++it;
	}
	if (filterChanged) UpdateFilter();
}

void PhysicsJoints::Place(Joint& joint, const PhysicsBody& body, const PhysicsBody* target)
{
	const auto& settings = joint.settings;
	const float4x4 matrix = WorldMatrix(joint.object);
	const float3 anchor = matrix.TransformPos(settings.anchor);
	float3 axis = matrix.TransformDir(settings.axis);
	if (axis.LengthSq() < 1e-12f) axis = {1, 0, 0};
	axis.Normalize();
	const float3 normal = axis.Perpendicular();

	float3 other = anchor;
	if (settings.shape == "DistanceJoint") other = joint.target ? WorldMatrix(joint.target).TransformPos(settings.connectedAnchor) : settings.connectedAnchor;
	auto frame = [&](const PhysicsBody* owner, const float3& point)
	{
		JPH::RVec3 position = JPH::RVec3::sZero();
		JPH::Quat rotation = JPH::Quat::sIdentity();
		if (owner) world.GetBodies().GetPositionAndRotation(owner->id, position, rotation);
		return Frame{rotation.InverseRotate(ToJolt(point) - position), rotation.InverseRotate(ToJolt(axis)), rotation.InverseRotate(ToJolt(normal))};
	};
	joint.own = frame(&body, anchor);
	joint.connected = frame(target, other);
	joint.placed = true;
}

void PhysicsJoints::Create(Joint& joint)
{
	const auto& settings = joint.settings;
	auto* body = world.FindBody(joint.object);
	if (!body || !body->rigidbody) return;
	auto* target = settings.connected.empty() ? nullptr : FindObject(world.GetRoot(), settings.connected);
	// The joint waits while its connected object is missing or inactive.
	if (!settings.connected.empty() && !target) return;
	auto* targetBody = target ? world.FindOwner(target) : nullptr;
	if (targetBody == body) return;
	if (joint.target != target) joint.placed = false;
	joint.target = target;
	if (!joint.placed) Place(joint, *body, targetBody);

	// Jolt places constraints relative to the centres of mass.
	auto& jolt = world.GetSystem().GetBodyLockInterfaceNoLock();
	auto* second = jolt.TryGetBody(body->id);
	auto* first = targetBody ? jolt.TryGetBody(targetBody->id) : &JPH::Body::sFixedToWorld;
	if (!first || !second) return;
	const auto point1 = joint.connected.position - first->GetShape()->GetCenterOfMass();
	const auto point2 = joint.own.position - second->GetShape()->GetCenterOfMass();
	const auto& a = joint.connected;
	const auto& b = joint.own;
	constexpr auto space = JPH::EConstraintSpace::LocalToBodyCOM;

	if (settings.shape == "FixedJoint")
	{
		JPH::FixedConstraintSettings create;
		create.mSpace = space;
		create.mPoint1 = point1;
		create.mPoint2 = point2;
		create.mAxisX1 = a.axis;
		create.mAxisY1 = a.normal;
		create.mAxisX2 = b.axis;
		create.mAxisY2 = b.normal;
		joint.constraint = create.Create(*first, *second);
	}
	else if (settings.shape == "HingeJoint")
	{
		JPH::HingeConstraintSettings create;
		create.mSpace = space;
		create.mPoint1 = point1;
		create.mPoint2 = point2;
		create.mHingeAxis1 = a.axis;
		create.mNormalAxis1 = a.normal;
		create.mHingeAxis2 = b.axis;
		create.mNormalAxis2 = b.normal;
		if (settings.useLimits)
		{
			// Jolt needs some freedom between the limits.
			create.mLimitsMin = JPH::DegreesToRadians(settings.minLimit);
			create.mLimitsMax = std::max(JPH::DegreesToRadians(settings.maxLimit), create.mLimitsMin + 1e-4f);
		}
		create.mMotorSettings.SetTorqueLimit(settings.motorForce);
		auto* hinge = static_cast<JPH::HingeConstraint*>(create.Create(*first, *second));
		if (settings.useMotor)
		{
			hinge->SetMotorState(JPH::EMotorState::Velocity);
			hinge->SetTargetAngularVelocity(JPH::DegreesToRadians(settings.motorSpeed));
		}
		joint.constraint = hinge;
	}
	else if (settings.shape == "SliderJoint")
	{
		JPH::SliderConstraintSettings create;
		create.mSpace = space;
		create.mPoint1 = point1;
		create.mPoint2 = point2;
		create.mSliderAxis1 = a.axis;
		create.mNormalAxis1 = a.normal;
		create.mSliderAxis2 = b.axis;
		create.mNormalAxis2 = b.normal;
		if (settings.useLimits)
		{
			create.mLimitsMin = settings.minLimit;
			create.mLimitsMax = std::max(settings.maxLimit, settings.minLimit + 1e-4f);
		}
		create.mMotorSettings.SetForceLimit(settings.motorForce);
		auto* slider = static_cast<JPH::SliderConstraint*>(create.Create(*first, *second));
		if (settings.useMotor)
		{
			slider->SetMotorState(JPH::EMotorState::Velocity);
			slider->SetTargetVelocity(settings.motorSpeed);
		}
		joint.constraint = slider;
	}
	else if (settings.shape == "DistanceJoint")
	{
		JPH::DistanceConstraintSettings create;
		create.mSpace = space;
		create.mPoint1 = point1;
		create.mPoint2 = point2;
		create.mMinDistance = settings.minLimit;
		create.mMaxDistance = settings.maxLimit;
		create.mLimitsSpringSettings.mFrequency = settings.springFrequency;
		create.mLimitsSpringSettings.mDamping = settings.springDamping;
		joint.constraint = create.Create(*first, *second);
	}
	else if (settings.useLimits)
	{
		JPH::ConeConstraintSettings create;
		create.mSpace = space;
		create.mPoint1 = point1;
		create.mPoint2 = point2;
		create.mTwistAxis1 = a.axis;
		create.mTwistAxis2 = b.axis;
		create.mHalfConeAngle = JPH::DegreesToRadians(settings.maxLimit);
		joint.constraint = create.Create(*first, *second);
	}
	else
	{
		JPH::PointConstraintSettings create;
		create.mSpace = space;
		create.mPoint1 = point1;
		create.mPoint2 = point2;
		joint.constraint = create.Create(*first, *second);
	}
	joint.body = body;
	joint.targetBody = targetBody;
	filterChanged = true;
	world.GetSystem().AddConstraint(joint.constraint);
	world.GetBodies().ActivateBody(body->id);
	if (targetBody && targetBody->kind != PhysicsBodyKind::Static) world.GetBodies().ActivateBody(targetBody->id);
}

void PhysicsJoints::Destroy(Joint& joint)
{
	if (!joint.constraint) return;
	for (auto* body : {joint.body, joint.targetBody})
	{
		if (body && body->kind != PhysicsBodyKind::Static && !body->id.IsInvalid()) world.GetBodies().ActivateBody(body->id);
	}
	world.GetSystem().RemoveConstraint(joint.constraint);
	joint.constraint = nullptr;
	joint.body = joint.targetBody = nullptr;
	filterChanged = true;
}

void PhysicsJoints::Release(const PhysicsBody& body)
{
	for (auto& [id, joint] : joints)
	{
		if (joint.body == &body || joint.targetBody == &body) Destroy(joint);
	}
}

void PhysicsJoints::UpdateFilter()
{
	filterChanged = false;
	filter->pairs.clear();
	for (auto& [id, joint] : joints)
	{
		if (!joint.constraint || !joint.targetBody) continue;
		for (auto* body : {joint.body, joint.targetBody})
		{
			const auto index = body->id.GetIndex();
			world.GetBodies().SetCollisionGroup(body->id, JPH::CollisionGroup(filter, index, 0));
		}
		if (!joint.settings.collideConnected) filter->pairs.insert(PairOf(joint.body->id.GetIndex(), joint.targetBody->id.GetIndex()));
	}
}

float PhysicsJoints::Force(const Joint& joint, float delta)
{
	const auto* constraint = joint.constraint.GetPtr();
	float impulse = 0;
	switch (constraint->GetSubType())
	{
		case JPH::EConstraintSubType::Fixed: impulse = static_cast<const JPH::FixedConstraint*>(constraint)->GetTotalLambdaPosition().Length(); break;
		case JPH::EConstraintSubType::Hinge: impulse = static_cast<const JPH::HingeConstraint*>(constraint)->GetTotalLambdaPosition().Length(); break;
		case JPH::EConstraintSubType::Point: impulse = static_cast<const JPH::PointConstraint*>(constraint)->GetTotalLambdaPosition().Length(); break;
		case JPH::EConstraintSubType::Cone: impulse = static_cast<const JPH::ConeConstraint*>(constraint)->GetTotalLambdaPosition().Length(); break;
		case JPH::EConstraintSubType::Distance: impulse = std::abs(static_cast<const JPH::DistanceConstraint*>(constraint)->GetTotalLambdaPosition()); break;
		case JPH::EConstraintSubType::Slider:
		{
			const auto* slider = static_cast<const JPH::SliderConstraint*>(constraint);
			const auto side = slider->GetTotalLambdaPosition();
			const float along = slider->GetTotalLambdaPositionLimits();
			impulse = std::sqrt(side[0] * side[0] + side[1] * side[1] + along * along);
			break;
		}
		default: break;
	}
	return impulse / delta;
}

bool PhysicsJoints::Break(float delta)
{
	bool broken = false;
	for (auto& [id, joint] : joints)
	{
		const float limit = joint.settings.breakForce;
		if (!joint.constraint || limit <= 0 || Force(joint, delta) <= limit) continue;
		auto* group = joint.object->GetComponent<ComponentJoints>(JOINTS);
		for (auto& entry : group->entries)
		{
			if (entry.instanceId == id) entry.enabled = false;
		}
		Destroy(joint);
		broken = true;
	}
	return broken;
}
