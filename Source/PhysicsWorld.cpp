#include "PhysicsWorld.h"
#include "ComponentCharacterController.h"
#include "ComponentJoints.h"
#include "ComponentTransform.h"
#include "Tools/MathGeoLibUtilities.h"
#include "GameObject.h"

#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>

using JoltUtilities::FromJolt;
using JoltUtilities::ToJolt;

namespace
{
	constexpr JPH::ObjectLayer movingBit = 32, mixedBit = 64;
	constexpr JPH::uint maxBodies = 65536, maxPairs = 65536, maxContacts = 20480;
	constexpr JPH::uint stepMemory = 32 * 1024 * 1024;

	bool Same(const Quat& a, const Quat& b)
	{
		return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
	}

	bool Same(const float4x4& a, const float4x4& b)
	{
		return !std::memcmp(&a, &b, sizeof(float4x4));
	}

	// The scale along the axes of a rotation. Shear has no meaning for colliders, so it is left out.
	float3 FindScale(const float4x4& matrix, const Quat& rotation)
	{
		float3 scale;
		for (int i = 0; i < 3; ++i)
		{
			float3 axis = float3::zero;
			axis[i] = 1;
			scale[i] = rotation.Transform(axis).Dot(matrix.TransformDir(axis));
		}
		return scale;
	}

	Quat WorldRotation(GameObject* object)
	{
		ComponentTransform* transform = object ? object->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
		return transform ? transform->GetWorldRotation() : Quat::identity;
	}

	float4x4 ParentMatrix(GameObject* object)
	{
		ComponentTransform* transform = object->parent ? object->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
		return transform ? transform->GetWorldMatrix() : float4x4::identity;
	}

	bool SameShape(const ColliderSettings& a, const ColliderSettings& b)
	{
		return a.instanceId == b.instanceId && a.shape == b.shape && a.trigger == b.trigger &&
			MathGeoLibUtilities::EqualExact(a.center, b.center) && MathGeoLibUtilities::EqualExact(a.size, b.size) && a.radius == b.radius &&
			a.height == b.height && a.direction == b.direction && a.convex == b.convex;
	}

	JPH::EMotionType MotionType(PhysicsBodyKind kind)
	{
		switch (kind)
		{
			case PhysicsBodyKind::Kinematic:
				return JPH::EMotionType::Kinematic;
			case PhysicsBodyKind::Dynamic:
				return JPH::EMotionType::Dynamic;
			default:
				return JPH::EMotionType::Static;
		}
	}
}

#pragma region Filter
JPH::ObjectLayer PhysicsFilter::Layer(const PhysicsBody& body)
{
	JPH::ObjectLayer layer = JPH::ObjectLayer(body.object->layer);
	if (!body.colliders.empty())
	{
		const PhysicsCollider& first = body.colliders.front();
		layer = JPH::ObjectLayer(first.layer);
		const bool mixed = std::ranges::any_of(body.colliders, [&](const PhysicsCollider& collider)
		{
			return collider.layer != first.layer || collider.settings.trigger != first.settings.trigger;
		});
		if (mixed)
			layer |= mixedBit;
	}
	if (body.kind != PhysicsBodyKind::Static)
		layer |= movingBit;
	return layer;
}

bool PhysicsFilter::IsMixed(JPH::ObjectLayer layer)
{
	return (layer & mixedBit) != 0;
}

int PhysicsFilter::EngineLayer(JPH::ObjectLayer layer)
{
	return layer & 31;
}

JPH::BroadPhaseLayer PhysicsFilter::GetBroadPhaseLayer(JPH::ObjectLayer layer) const
{
	return JPH::BroadPhaseLayer(layer & movingBit ? 1 : 0);
}

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
const char* PhysicsFilter::GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const
{
	return layer == JPH::BroadPhaseLayer(0) ? "Static" : "Moving";
}
#endif

bool PhysicsFilter::ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer group) const
{
	return (layer & movingBit) || group == JPH::BroadPhaseLayer(1);
}

bool PhysicsFilter::ShouldCollide(JPH::ObjectLayer first, JPH::ObjectLayer second) const
{
	if (!(first & movingBit) && !(second & movingBit))
		return false;
	// The colliders of a mixed body decide one by one.
	if (IsMixed(first) || IsMixed(second))
		return true;
	return !(Physics::GetSettings().ignored[EngineLayer(first)] & (1u << EngineLayer(second)));
}

bool PhysicsFilter::ShouldCollide(const JPH::Body& first, const JPH::Shape* firstShape, const JPH::SubShapeID& firstPart,
	const JPH::Body& second, const JPH::Shape* secondShape, const JPH::SubShapeID& secondPart) const
{
	if (!IsMixed(first.GetObjectLayer()) && !IsMixed(second.GetObjectLayer()))
		return true;
	const PhysicsBody& a = *reinterpret_cast<const PhysicsBody*>(first.GetUserData());
	const PhysicsBody& b = *reinterpret_cast<const PhysicsBody*>(second.GetUserData());
	// Jolt also asks about the whole compound before it looks at the parts.
	if (a.compound && (firstShape == a.compound || firstShape == a.shape))
		return true;
	if (b.compound && (secondShape == b.compound || secondShape == b.shape))
		return true;
	const PhysicsCollider* firstCollider = a.FindCollider(firstPart);
	const PhysicsCollider* secondCollider = b.FindCollider(secondPart);
	if (!firstCollider || !secondCollider)
		return false;
	if (Physics::GetSettings().ignored[firstCollider->layer] & (1u << secondCollider->layer))
		return false;
	// Two bodies that nothing can push only report triggers.
	return first.IsDynamic() || second.IsDynamic() || firstCollider->settings.trigger || secondCollider->settings.trigger;
}
#pragma endregion

PhysicsWorld::PhysicsWorld(GameObject* root) : root(root)
{
	system.Init(maxBodies, 0, maxPairs, maxContacts, filter, filter, filter);
	system.SetContactListener(&contacts);
	system.SetSimShapeFilter(&filter);
	JPH::PhysicsSettings settings;
	// Resting bodies may sink this far into each other, in metres. The default of 2 cm is visible.
	settings.mPenetrationSlop = 0.005f;
	system.SetPhysicsSettings(settings);
	ApplySettings();
}

PhysicsWorld::~PhysicsWorld()
{
	for (PhysicsBody* body : sequence)
	{
		joints.Release(*body);
		if (!body->id.IsInvalid())
		{
			GetBodies().RemoveBody(body->id);
			GetBodies().DestroyBody(body->id);
		}
	}
}

JPH::TempAllocator& PhysicsWorld::GetAllocator()
{
	if (!allocator)
		allocator = std::make_unique<JPH::TempAllocatorImplWithMallocFallback>(stepMemory);
	return *allocator;
}

void PhysicsWorld::ApplySettings()
{
	system.SetGravity(ToJolt(Physics::GetSettings().gravity));
	for (PhysicsBody* body : sequence)
	{
		// The layers of a mixed body are only checked when its contacts are found again.
		if (!body->id.IsInvalid() && body->compound)
			GetBodies().InvalidateContactCache(body->id);
	}
	WakeAll();
}

void PhysicsWorld::WakeAll()
{
	for (PhysicsBody* body : sequence)
	{
		if (body->kind != PhysicsBodyKind::Static && !body->id.IsInvalid())
			GetBodies().ActivateBody(body->id);
	}
}

#pragma region Scene
void PhysicsWorld::Sync()
{
	if (!dirty)
		return;
	dirty = false;
	++generation;
	order = 0;
	created = 0;
	const std::vector<PhysicsBody*> previous = std::exchange(sequence, {});
	Visit(root, {});

	for (PhysicsBody* body : previous)
	{
		if (body->generation == generation)
			continue;
		DestroyBody(*body);
		if (FindCapsule(*body))
			characters.erase(body->object);
		else
			bodies.erase(body->object);
	}
	for (PhysicsBody* body : sequence)
	{
		UpdateBody(*body);
	}
	for (PhysicsBody* body : sequence)
	{
		if (PhysicsCharacter* character = FindCapsule(*body))
			character->Update(*this, body->teleported);
		body->teleported = false;
	}
	joints.Finish(generation);
	contacts.ReleaseUnused(generation);
	shapes.ReleaseUnused();
	constexpr size_t manyBodies = 128;
	if (created >= manyBodies)
		system.OptimizeBroadPhase();
}

void PhysicsWorld::Visit(GameObject* object, Context context)
{
	if (!object->active)
		return;
	ComponentTransform* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
	if (!transform)
	{
		// The children do not inherit anything through an object without a Transform.
		for (GameObject* child : object->children)
		{
			Visit(child, {});
		}
		return;
	}
	const float4x4 stored = transform->GetWorldMatrix();
	const float4x4 world = stored.Transposed();
	const Quat local = transform->GetRotationAsQuat();
	context.rotation = context.rotation * local;

	ComponentRigidbody* rigidbody = object->GetComponent<ComponentRigidbody>(RIGIDBODY);
	ComponentCharacterController* controller = object->GetComponent<ComponentCharacterController>(CHARACTER_CONTROLLER);
	ComponentColliders* colliders = object->GetComponent<ComponentColliders>(COLLIDERS);
	const bool character = controller && controller->active;
	const bool rigid = !character && rigidbody && rigidbody->active;
	const bool solid = colliders && colliders->active && !colliders->entries.empty();
	PhysicsBody* body = context.body;
	if (character || rigid || (!body && solid))
	{
		std::pair<std::unordered_map<const GameObject*, PhysicsBody>::iterator, bool> itPair = bodies.try_emplace(object);
		std::unordered_map<const GameObject*, PhysicsBody>::iterator& it = itPair.first;
		bool& added = itPair.second;
		body = &it->second;
		if (!added && body->objectId != object->uuid)
		{
			// Another object took the address of a deleted one.
			DestroyBody(*body);
			*body = {};
		}
		PhysicsBodyKind kind = PhysicsBodyKind::Static;
		if (character)
			kind = PhysicsBodyKind::Kinematic;
		if (rigid)
		{
			const bool locked = rigidbody->settings.constraints == RigidbodyLocks::All;
			kind = rigidbody->settings.isKinematic || locked ? PhysicsBodyKind::Kinematic : PhysicsBodyKind::Dynamic;
		}
		if (body->rigidbody != (rigid ? rigidbody : nullptr) || body->character != character)
		{
			body->changed = true;
			body->rigidbody = rigid ? rigidbody : nullptr;
			body->character = character;
		}
		Track(*body, object, kind, world, context);
		context.relative = float4x4::Scale(body->scale, float3::zero);
		context.relativeRotation = Quat::identity;
		// Colliders below a static one stay separate, so moving one object never rebuilds the others.
		if (character || rigid)
			context.body = body;
	}
	else if (body)
	{
		context.relative = context.relative * transform->localTransform.Transposed();
		context.relativeRotation = context.relativeRotation * local;
	}
	if (character)
		TrackCharacter(object, world, context);
	if (solid && body)
		AddColliders(*body, object, context);
	if (ComponentJoints* group = object->GetComponent<ComponentJoints>(JOINTS); group && group->active)
		joints.Track(object, *group, generation);

	context.parent = stored;
	for (GameObject* child : object->children)
	{
		Visit(child, context);
	}
}

PhysicsBody& PhysicsWorld::Track(PhysicsBody& body, GameObject* object, PhysicsBodyKind kind, const float4x4& world, const Context& context)
{
	ComponentTransform* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
	const bool first = !body.object;
	body.object = object;
	if (body.objectId != object->uuid)
		body.objectId = object->uuid;
	body.generation = generation;
	body.cursor = 0;
	if (body.kind != kind)
	{
		body.kind = kind;
		body.changed = true;
	}
	sequence.push_back(&body);

	const float3 scale = FindScale(world, context.rotation);
	// Rotations round differently, which must not rebuild the shape.
	constexpr float tolerance = 1e-4f;
	if (first || (scale - body.scale).Abs().MaxElement() > tolerance * std::max(1.f, scale.Abs().MaxElement()))
	{
		body.scale = scale;
		body.changed = true;
	}

	const bool parentMoved = first || !Same(context.parent, body.seen.parent);
	const bool moved = parentMoved || !MathGeoLibUtilities::EqualExact(transform->position, body.seen.position);
	const bool turned = parentMoved || !MathGeoLibUtilities::EqualExact(transform->rotation, body.seen.rotation);
	if (moved)
		body.pose.position = world.TranslatePart();
	if (turned)
		body.pose.rotation = context.rotation;
	if (moved || turned)
	{
		body.previous = body.pose;
		body.teleported = true;
		body.seen = {transform->position, transform->rotation, context.parent};
		body.exact = true;
	}
	return body;
}

void PhysicsWorld::AddColliders(PhysicsBody& body, GameObject* object, const Context& context)
{
	PhysicsCollider place;
	place.position = context.relative.TranslatePart();
	place.rotation = context.relativeRotation;
	place.scale = FindScale(context.relative, context.relativeRotation);
	const Meshe* mesh = nullptr;
	bool searched = false;
	for (ColliderSettings& entry : object->GetComponent<ComponentColliders>(COLLIDERS)->entries)
	{
		if (!entry.enabled)
			continue;
		const bool needsMesh = entry.shape == "MeshCollider";
		if (needsMesh && !searched)
		{
			mesh = ComponentColliders::MeshOf(object);
			searched = true;
		}
		if (!PhysicsShapes::HasGeometry(entry, mesh, place.scale))
			continue;
		AddCollider(body, object, entry, needsMesh ? mesh : nullptr, place);
	}
}

void PhysicsWorld::AddCollider(
	PhysicsBody& body, GameObject* object, const ColliderSettings& settings, const Meshe* mesh, const PhysicsCollider& place)
{
	if (body.cursor == body.colliders.size())
	{
		body.colliders.emplace_back();
		body.changed = true;
	}
	PhysicsCollider& collider = body.colliders[body.cursor++];
	const bool same = collider.identity && SameShape(collider.settings, settings) && collider.mesh == mesh && collider.layer == object->layer &&
		MathGeoLibUtilities::EqualExact(collider.position, place.position) && MathGeoLibUtilities::EqualExact(collider.scale, place.scale) &&
		Same(collider.rotation, place.rotation);
	if (same)
	{
		collider.settings.friction = settings.friction;
		collider.settings.bounciness = settings.bounciness;
	}
	else
	{
		collider = place;
		collider.settings = settings;
		collider.mesh = mesh;
		collider.layer = object->layer;
		collider.identity = contacts.FindIdentity(settings.instanceId);
		body.changed = true;
	}
	collider.object = object;
	collider.order = order++;
	PhysicsColliderIdentity& identity = *collider.identity;
	if (identity.objectId != object->uuid)
		identity.objectId = object->uuid;
	if (identity.shape != settings.shape)
		identity.shape = settings.shape;
	static const std::string none;
	const std::string& owner = body.rigidbody || body.character ? body.objectId : none;
	if (identity.bodyId != owner)
		identity.bodyId = owner;
	identity.body = &body;
	identity.generation = generation;
}

void PhysicsWorld::TrackCharacter(GameObject* object, const float4x4& world, const Context& context)
{
	ComponentCharacterController* component = object->GetComponent<ComponentCharacterController>(CHARACTER_CONTROLLER);
	std::pair<std::unordered_map<const GameObject*, PhysicsCharacter>::iterator, bool> itPair = characters.try_emplace(object);
	std::unordered_map<const GameObject*, PhysicsCharacter>::iterator& it = itPair.first;
	bool& added = itPair.second;
	PhysicsCharacter& character = it->second;
	if (!added && character.body.objectId != object->uuid)
	{
		DestroyBody(character.body);
		character = {};
	}
	character.component = component;
	PhysicsBody& body = character.body;
	body.character = true;
	Track(body, object, PhysicsBodyKind::Kinematic, world, context);

	const CharacterSettings& settings = component->settings;
	const float3 scale = body.scale.Abs();
	character.radius = std::max(settings.radius * std::max(scale.x, scale.z), 0.001f);
	character.height = std::max(settings.height * scale.y, character.radius * 2);
	character.step = settings.stepOffset * scale.y;
	const float3 offset =
		context.rotation.Transform({body.scale.x * settings.center.x, body.scale.y * settings.center.y, body.scale.z * settings.center.z});
	if (!MathGeoLibUtilities::EqualExact(offset, character.offset))
	{
		character.offset = offset;
		body.teleported = true;
	}
	// The capsule stands upright however the object turns.
	body.pose.rotation = body.previous.rotation = Quat::identity;

	ColliderSettings capsule;
	capsule.instanceId = component->uuid;
	capsule.shape = "CharacterController";
	capsule.radius = character.radius;
	capsule.height = character.height;
	PhysicsCollider place;
	AddCollider(body, object, capsule, nullptr, place);
}
#pragma endregion

#pragma region Bodies
void PhysicsWorld::UpdateBody(PhysicsBody& body)
{
	if (body.cursor != body.colliders.size())
	{
		body.colliders.resize(body.cursor);
		body.changed = true;
	}
	if (body.rigidbody && body.rigidbody->settings.constraints != body.settings.constraints)
		body.changed = true;
	if (body.changed)
	{
		DestroyBody(body);
		CreateBody(body);
		return;
	}
	if (body.id.IsInvalid())
		return;
	if (body.rigidbody && body.rigidbody->settings != body.settings)
		ApplyBodySettings(body);
	if (!body.teleported)
		return;

	WakeNeighbours(body);
	const JPH::EActivation activation = body.kind == PhysicsBodyKind::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate;
	GetBodies().SetPositionAndRotation(body.id, FindPosition(body), ToJolt(body.pose.rotation), activation);
	WakeNeighbours(body);
}

void PhysicsWorld::CreateBody(PhysicsBody& body)
{
	body.changed = false;
	body.compound = nullptr;
	body.shape = nullptr;
	if (body.rigidbody)
		body.settings = body.rigidbody->settings;
	if (body.colliders.empty() && !body.rigidbody)
		return;
	if (!body.pose.position.IsFinite() || !body.pose.rotation.IsFinite())
		return;

	const bool dynamic = body.kind == PhysicsBodyKind::Dynamic;
	const bool moving = body.kind != PhysicsBodyKind::Static;
	if (dynamic)
		WarnAboutMesh(body);
	PhysicsShapes::Result result = shapes.CreateBody(body);
	body.shape = result.shape;
	body.compound = result.compound;

	JPH::BodyCreationSettings settings(
		result.shape, FindPosition(body), ToJolt(body.pose.rotation), MotionType(body.kind), PhysicsFilter::Layer(body));
	settings.mUserData = reinterpret_cast<JPH::uint64>(&body);
	const std::ptrdiff_t triggers = std::ranges::count_if(body.colliders, [](PhysicsCollider& collider)
	{
		return collider.settings.trigger;
	});
	settings.mIsSensor = triggers > 0 && size_t(triggers) == body.colliders.size();
	// Triggers inside a solid body must also notice bodies that nothing can push.
	settings.mCollideKinematicVsNonDynamic = triggers > 0 && !settings.mIsSensor && moving;
	// Merged contacts would forget which collider they belong to.
	settings.mUseManifoldReduction = body.colliders.size() < 2;
	if (moving)
	{
		settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
		settings.mMassPropertiesOverride = result.mass;
	}
	if (dynamic)
		settings.mAllowedDOFs = JPH::EAllowedDOFs(RigidbodyLocks::All & ~body.settings.constraints);
	body.id = GetBodies().CreateAndAddBody(settings, moving ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
	if (body.id.IsInvalid())
	{
		if (!reportedLimit)
			LOG(LOG_TYPE::ERRO, "The scene has more than %u physics bodies. The others do not collide.", maxBodies);
		reportedLimit = true;
		return;
	}
	++created;
	if (body.rigidbody)
	{
		ApplyBodySettings(body);
		RigidbodyMotion& motion = body.rigidbody->motion;
		motion.centerOfMass = FromJolt(result.shape->GetCenterOfMass());
		if (dynamic)
			GetBodies().SetLinearAndAngularVelocity(body.id, ToJolt(motion.velocity), ToJolt(motion.angularVelocity));
	}
	WakeNeighbours(body);
}

void PhysicsWorld::DestroyBody(PhysicsBody& body)
{
	joints.Release(body);
	if (body.id.IsInvalid())
		return;
	WakeNeighbours(body);
	GetBodies().RemoveBody(body.id);
	GetBodies().DestroyBody(body.id);
	body.id = {};
}

void PhysicsWorld::ApplyBodySettings(PhysicsBody& body)
{
	const RigidbodySettings& settings = body.settings = body.rigidbody->settings;
	if (body.kind != PhysicsBodyKind::Dynamic)
		return;
	JPH::BodyInterface& jolt = GetBodies();
	jolt.SetGravityFactor(body.id, settings.useGravity ? 1.f : 0.f);
	jolt.SetMotionQuality(body.id, settings.continuous ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete);
	JPH::BodyLockWrite lock(system.GetBodyLockInterfaceNoLock(), body.id);
	JPH::MotionProperties* motion = lock.GetBody().GetMotionProperties();
	motion->SetLinearDamping(settings.linearDamping);
	motion->SetAngularDamping(settings.angularDamping);
	motion->ScaleToMass(settings.mass);
	jolt.ActivateBody(body.id);
}

// Bodies that sleep against this one have to notice that it changed.
void PhysicsWorld::WakeNeighbours(const PhysicsBody& body)
{
	if (!simulating || body.id.IsInvalid())
		return;
	JPH::AABox bounds = GetBodies().GetTransformedShape(body.id).GetWorldSpaceBounds();
	if (!bounds.IsValid())
		return;
	bounds.ExpandBy(JPH::Vec3::sReplicate(0.05f));
	GetBodies().ActivateBodiesInAABox(bounds, {}, {});
}

void PhysicsWorld::WarnAboutMesh(const PhysicsBody& body)
{
	if (!simulating)
		return;
	for (const PhysicsCollider& collider : body.colliders)
	{
		if (collider.settings.shape != "MeshCollider" || collider.settings.convex || !warned.insert(collider.identity->key).second)
			continue;
		LOG(LOG_TYPE::ATTENTION, "%s has a moving Mesh Collider, which collides as its convex hull. Turn on Convex to accept this.",
			collider.object->name.c_str());
	}
}

PhysicsCharacter* PhysicsWorld::FindCapsule(const PhysicsBody& body)
{
	PhysicsCharacter* character = body.character ? FindCharacter(body.object) : nullptr;
	return character && &character->body == &body ? character : nullptr;
}

JPH::Vec3 PhysicsWorld::FindPosition(const PhysicsBody& body)
{
	const PhysicsCharacter* character = FindCapsule(body);
	return ToJolt(character ? body.pose.position + character->offset : body.pose.position);
}

PhysicsBody* PhysicsWorld::FindBody(const GameObject* object)
{
	std::unordered_map<const GameObject*, PhysicsBody>::iterator it = bodies.find(object);
	return it == bodies.end() || it->second.id.IsInvalid() ? nullptr : &it->second;
}

PhysicsBody* PhysicsWorld::FindOwner(GameObject* object)
{
	for (GameObject* node = object; node; node = node->parent)
	{
		if (PhysicsCharacter* character = FindCharacter(node))
			return &character->body;
		PhysicsBody* body = FindBody(node);
		if (body && (body->rigidbody || node == object))
			return body;
		if (!node->GetComponent(TRANSFORM))
			break;
	}
	return nullptr;
}

PhysicsCharacter* PhysicsWorld::FindCharacter(const GameObject* object)
{
	std::unordered_map<const GameObject*, PhysicsCharacter>::iterator it = characters.find(object);
	return it == characters.end() ? nullptr : &it->second;
}
#pragma endregion

#pragma region Motion
void PhysicsWorld::PushMotion(PhysicsBody& body, float delta)
{
	RigidbodyMotion& motion = body.rigidbody->motion;
	JPH::BodyInterface& jolt = GetBodies();
	const JPH::BodyID id = body.id;
	if (body.kind == PhysicsBodyKind::Kinematic)
	{
		if (motion.moves || motion.turns)
		{
			const float3 position = motion.moves ? motion.targetPosition : body.pose.position;
			const Quat rotation = motion.turns ? motion.targetRotation : body.pose.rotation;
			jolt.MoveKinematic(id, ToJolt(position), ToJolt(rotation), delta);
			body.driven = true;
		}
		motion.ClearRequests();
		return;
	}
	if (motion.sleepChanged && !motion.sleeping)
		jolt.ActivateBody(id);
	if (motion.moves || motion.turns)
	{
		if (motion.moves)
			body.pose.position = motion.targetPosition;
		if (motion.turns)
			body.pose.rotation = motion.targetRotation;
		jolt.SetPositionAndRotation(id, ToJolt(body.pose.position), ToJolt(body.pose.rotation), JPH::EActivation::Activate);
	}
	if (motion.angularAcceleration.LengthSq() > 0)
	{
		motion.angularVelocity += motion.angularAcceleration * delta;
		motion.velocityChanged = true;
	}
	if (motion.velocityChanged)
	{
		jolt.SetLinearAndAngularVelocity(id, ToJolt(motion.velocity), ToJolt(motion.angularVelocity));
		jolt.ActivateBody(id);
	}
	if (motion.force.LengthSq() > 0 || motion.torque.LengthSq() > 0)
		jolt.AddForceAndTorque(id, ToJolt(motion.force), ToJolt(motion.torque));
	if (motion.impulse.LengthSq() > 0)
		jolt.AddImpulse(id, ToJolt(motion.impulse));
	if (motion.angularImpulse.LengthSq() > 0)
		jolt.AddAngularImpulse(id, ToJolt(motion.angularImpulse));
	if (motion.sleepChanged && motion.sleeping)
		jolt.DeactivateBody(id);
	motion.ClearRequests();
}

void PhysicsWorld::PullMotion(PhysicsBody& body)
{
	JPH::BodyInterface& jolt = GetBodies();
	RigidbodyMotion& motion = body.rigidbody->motion;
	const bool active = jolt.IsActive(body.id);
	const bool kinematic = body.kind == PhysicsBodyKind::Kinematic;
	motion.sleeping = !active;
	if (kinematic && !body.driven)
	{
		motion.velocity = motion.angularVelocity = float3::zero;
		return;
	}
	if (!active && !body.activeBeforeStep)
		return;

	JPH::RVec3 position;
	JPH::Quat rotation;
	JPH::Vec3 velocity, angularVelocity;
	jolt.GetPositionAndRotation(body.id, position, rotation);
	jolt.GetLinearAndAngularVelocity(body.id, velocity, angularVelocity);
	body.pose = {FromJolt(position), FromJolt(rotation)};
	motion.velocity = FromJolt(velocity);
	motion.angularVelocity = FromJolt(angularVelocity);
	// A kinematic body only moves while scripts ask for it.
	if (kinematic)
		jolt.SetLinearAndAngularVelocity(body.id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
}

Scripts::StepResult PhysicsWorld::Step(float delta, bool impulses)
{
	simulating = true;
	Sync();
	if (!jobs)
	{
		const int threads = std::clamp(int(std::thread::hardware_concurrency()) - 1, 1, 8);
		jobs = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, threads);
	}
	for (PhysicsBody* body : sequence)
	{
		if (body->id.IsInvalid() || body->kind == PhysicsBodyKind::Static)
			continue;
		body->previous = body->pose;
		body->driven = false;
		if (body->rigidbody)
			PushMotion(*body, delta);
		body->activeBeforeStep = GetBodies().IsActive(body->id);
	}

	contacts.BeginStep(delta, impulses);
	const JPH::EPhysicsUpdateError error = system.Update(delta, 1, &GetAllocator(), jobs.get());
	if (error != JPH::EPhysicsUpdateError::None && !reportedLimit)
	{
		reportedLimit = true;
		LOG(LOG_TYPE::ATTENTION, "The physics step has too many contacts. Some bodies can pass through each other.");
	}

	for (PhysicsBody* body : sequence)
	{
		if (body->rigidbody && !body->id.IsInvalid())
			PullMotion(*body);
	}
	for (PhysicsBody* body : sequence)
	{
		if (PhysicsCharacter* character = FindCapsule(*body))
			character->Refresh(*this);
	}
	if (joints.Break(delta))
		dirty = true;
	WritePoses(1, true);

	const std::vector<Scripts::ContactEvent>& events = contacts.EndStep();
	return {events.data(), contacts.GetPoints().data(), int(events.size())};
}

void PhysicsWorld::WritePose(PhysicsBody& body, const PhysicsPose& pose)
{
	GameObject* object = body.object;
	ComponentTransform* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
	const float4x4 parent = ParentMatrix(object);
	const float4x4 matrix = parent.Transposed();
	if (std::abs(matrix.Determinant3()) < 1e-8f)
		return;
	transform->position = matrix.Inverted().TransformPos(pose.position);
	transform->rotation = MathGeoLibUtilities::ToEulerDegrees(WorldRotation(object->parent).Inverted() * pose.rotation);
	body.seen = {transform->position, transform->rotation, parent};
}

// Bodies come parents first, so each one can use its parent's final pose.
void PhysicsWorld::WritePoses(float blend, bool exact)
{
	for (PhysicsBody* body : sequence)
	{
		if (body->kind == PhysicsBodyKind::Static || body->id.IsInvalid())
			continue;
		const bool parentMoved = !Same(ParentMatrix(body->object), body->seen.parent);
		const bool simulated = body->rigidbody && (body->kind == PhysicsBodyKind::Dynamic || body->driven);
		if (!simulated)
		{
			if (!parentMoved)
				continue;
			// Kinematic bodies and characters follow their parent, but only to poses that were simulated.
			ComponentTransform* transform = body->object->GetComponent<ComponentTransform>(TRANSFORM);
			body->seen.parent = ParentMatrix(body->object);
			if (!exact)
				continue;
			PhysicsCharacter* character = FindCapsule(*body);
			body->pose.position = transform->GetWorldMatrix().Transposed().TranslatePart();
			if (!character)
				body->pose.rotation = WorldRotation(body->object);
			body->previous = body->pose;
			GetBodies().SetPositionAndRotation(body->id, FindPosition(*body), ToJolt(body->pose.rotation), JPH::EActivation::Activate);
			if (character)
				character->Update(*this, true);
			continue;
		}
		const bool moved = !(body->previous == body->pose);
		const bool between = !exact && moved && body->settings.interpolate && blend < 1;
		if (!parentMoved && !between && body->exact && !(exact && moved))
			continue;
		PhysicsPose shown = body->pose;
		if (between)
		{
			shown.position = body->previous.position.Lerp(body->pose.position, blend);
			shown.rotation = body->previous.rotation.Slerp(body->pose.rotation, blend);
		}
		WritePose(*body, shown);
		body->exact = !between;
	}
}

void PhysicsWorld::RestorePoses()
{
	// Scene changes come first, or they would be mistaken for poses that this world wrote.
	Sync();
	WritePoses(1, false);
}

void PhysicsWorld::Interpolate(float blend)
{
	Sync();
	WritePoses(blend, false);
}

void PhysicsWorld::MoveCharacter(PhysicsCharacter& character, const float3& displacement, float delta)
{
	PhysicsBody& body = character.body;
	body.pose.position = character.Move(*this, displacement, delta);
	body.previous = body.pose;
	ComponentTransform* transform = body.object->GetComponent<ComponentTransform>(TRANSFORM);
	const float4x4 parent = ParentMatrix(body.object);
	const float4x4 matrix = parent.Transposed();
	if (std::abs(matrix.Determinant3()) < 1e-8f)
		return;
	transform->position = matrix.Inverted().TransformPos(body.pose.position);
	body.seen = {transform->position, transform->rotation, parent};
	GetBodies().SetPositionAndRotation(body.id, FindPosition(body), JPH::Quat::sIdentity(), JPH::EActivation::Activate);
	// The other colliders of the character and its kinematic children move along.
	Invalidate();
}
#pragma endregion

JPH::uint PhysicsFilter::GetNumBroadPhaseLayers() const
{
	return 2;
}

GameObject* PhysicsWorld::GetRoot() const
{
	return root;
}

void PhysicsWorld::Invalidate()
{
	dirty = true;
}

JPH::PhysicsSystem& PhysicsWorld::GetSystem()
{
	return system;
}

JPH::BodyInterface& PhysicsWorld::GetBodies()
{
	return system.GetBodyInterfaceNoLock();
}

PhysicsContacts& PhysicsWorld::GetContacts()
{
	return contacts;
}
