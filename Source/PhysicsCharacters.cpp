#include "PhysicsCharacters.h"
#include "GameObject.h"
#include "PhysicsWorld.h"

#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>

#include <algorithm>
#include <cmath>

using JoltUtilities::FromJolt;
using JoltUtilities::ToJolt;

namespace
{
	// Leaves out everything that the character passes through.
	class CharacterFilter final : public JPH::ObjectLayerFilter, public JPH::BodyFilter, public JPH::ShapeFilter
	{
	public:
		CharacterFilter(PhysicsWorld& world, const PhysicsCharacter& character)
			: world(world), object(character.body.object), layer(character.body.object->layer)
		{
		}

		bool ShouldCollide(JPH::ObjectLayer other) const override
		{
			return PhysicsFilter::IsMixed(other) || !Ignores(PhysicsFilter::EngineLayer(other));
		}

		bool ShouldCollide(const JPH::BodyID&) const override
		{
			return true;
		}

		bool ShouldCollideLocked(const JPH::Body& body) const override
		{
			return !body.IsSensor() && reinterpret_cast<const PhysicsBody*>(body.GetUserData())->object != object;
		}

		bool ShouldCollide(const JPH::Shape* shape, const JPH::SubShapeID& part) const override
		{
			const PhysicsBody& body = *reinterpret_cast<const PhysicsBody*>(world.GetBodies().GetUserData(mBodyID2));
			if (body.compound && (shape == body.compound || shape == body.shape))
				return true;
			const PhysicsCollider* collider = body.FindCollider(part);
			return collider && !collider->settings.trigger && !Ignores(collider->layer);
		}

		bool ShouldCollide(const JPH::Shape*, const JPH::SubShapeID&, const JPH::Shape* shape, const JPH::SubShapeID& part) const override
		{
			return ShouldCollide(shape, part);
		}

	private:
		bool Ignores(int other) const
		{
			return (Physics::GetSettings().ignored[layer] & (1u << other)) != 0;
		}

		PhysicsWorld& world;
		const GameObject* object;
		int layer;
	};
}

void PhysicsCharacter::Update(PhysicsWorld& world, bool teleported)
{
	const CharacterSettings& settings = component->settings;
	// Jolt keeps a small gap around the character. Taking it off the capsule lets the character touch at its real size.
	const float padding = std::min(0.02f, radius * 0.1f);
	const float innerRadius = radius - padding, innerHeight = height - padding * 2;
	const JPH::Vec3 position = ToJolt(body.pose.position + offset);
	if (!controller || shapeRadius != innerRadius || shapeHeight != innerHeight)
	{
		shapeRadius = innerRadius;
		shapeHeight = innerHeight;
		JPH::CharacterVirtualSettings create;
		create.mShape = PhysicsShapes::CreateCapsule(innerRadius, innerHeight);
		create.mCharacterPadding = padding;
		// Jolt also lifts the shape by the padding, which would leave the character above its object.
		create.mShapeOffset = JPH::Vec3(0, -padding, 0);
		controller = new JPH::CharacterVirtual(&create, position, JPH::Quat::sIdentity(), &world.GetSystem());
	}
	controller->SetMaxSlopeAngle(JPH::DegreesToRadians(settings.slopeLimit));
	controller->SetMaxStrength(settings.pushForce);
	if (teleported)
		controller->SetPosition(position);
}

float3 PhysicsCharacter::Move(PhysicsWorld& world, const float3& displacement, float delta)
{
	const JPH::Vec3 before = controller->GetPosition();
	const CharacterFilter filter(world, *this);
	controller->SetLinearVelocity(ToJolt(displacement) / delta);
	JPH::CharacterVirtual::ExtendedUpdateSettings update;
	const bool rising = displacement.y > 0;
	update.mStickToFloorStepDown = rising ? JPH::Vec3::sZero() : JPH::Vec3(0, -step, 0);
	update.mWalkStairsStepUp = rising ? JPH::Vec3::sZero() : JPH::Vec3(0, step, 0);
	controller->ExtendedUpdate(delta, world.GetSystem().GetGravity(), update, {}, filter, filter, filter, world.GetAllocator());
	ReportContacts(world);

	const JPH::Vec3 after = controller->GetPosition();
	component->grounded = controller->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
	component->velocity = FromJolt((after - before) / delta);
	return body.pose.position + FromJolt(after - before);
}

void PhysicsCharacter::Refresh(PhysicsWorld& world)
{
	const CharacterFilter filter(world, *this);
	controller->SetLinearVelocity(JPH::Vec3::sZero());
	controller->RefreshContacts({}, filter, filter, filter, world.GetAllocator());
	ReportContacts(world);
}

void PhysicsCharacter::ReportContacts(PhysicsWorld& world)
{
	const PhysicsCollider& own = body.colliders.front();
	for (const JPH::CharacterContact& contact : controller->GetActiveContacts())
	{
		if (!contact.mHadCollision || contact.mWasDiscarded || contact.mBodyB.IsInvalid())
			continue;
		const PhysicsBody& other = *reinterpret_cast<const PhysicsBody*>(world.GetBodies().GetUserData(contact.mBodyB));
		const PhysicsCollider* collider = other.FindCollider(contact.mSubShapeIDB);
		if (!collider)
			continue;
		const float3 velocity = FromJolt(contact.mLinearVelocity) - component->velocity;
		world.GetContacts().AddCharacterContact(own, *collider, FromJolt(contact.mPosition), FromJolt(-contact.mContactNormal), velocity);
	}
}
