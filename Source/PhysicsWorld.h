#pragma once
#include "JoltUtilities.h"
#include "Physics.h"
#include "PhysicsBody.h"
#include "PhysicsCharacters.h"
#include "PhysicsContacts.h"
#include "PhysicsJoints.h"
#include "PhysicsShapes.h"

#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/SimShapeFilter.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <memory>
#include <set>
#include <unordered_map>

// Decides which bodies can touch. A Jolt object layer holds the engine layer and what kind of body it is.
class PhysicsFilter final : public JPH::BroadPhaseLayerInterface,
							public JPH::ObjectVsBroadPhaseLayerFilter,
							public JPH::ObjectLayerPairFilter,
							public JPH::SimShapeFilter
{
public:
	static JPH::ObjectLayer Layer(const PhysicsBody& body);
	// The body has colliders on several layers, or both solid colliders and triggers.
	static bool IsMixed(JPH::ObjectLayer layer);
	static int EngineLayer(JPH::ObjectLayer layer);

	JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
	JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override;
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
	const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override;
#endif
	bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer group) const override;
	bool ShouldCollide(JPH::ObjectLayer first, JPH::ObjectLayer second) const override;
	bool ShouldCollide(const JPH::Body& first, const JPH::Shape* firstShape, const JPH::SubShapeID& firstPart,
		const JPH::Body& second, const JPH::Shape* secondShape, const JPH::SubShapeID& secondPart) const override;
};

// The Jolt world of one scene. It mirrors the scene's physics components and moves their objects.
class PhysicsWorld
{
public:
	explicit PhysicsWorld(GameObject* root);
	~PhysicsWorld();
	PhysicsWorld(const PhysicsWorld&) = delete;
	PhysicsWorld& operator=(const PhysicsWorld&) = delete;

	GameObject* GetRoot() const { return root; }
	void Invalidate() { dirty = true; }
	// Copies scene changes into the world. Cheap when nothing was invalidated.
	void Sync();

	// Puts every object at its simulated pose before scripts run a fixed update.
	void RestorePoses();
	Scripts::StepResult Step(float delta, bool impulses);
	// Shows the moving objects between their last two poses.
	void Interpolate(float blend);

	void ApplySettings();
	void WakeAll();

	PhysicsBody* FindBody(const GameObject* object);
	// The body that moves the object, which can belong to one of its parents.
	PhysicsBody* FindOwner(GameObject* object);
	PhysicsCharacter* FindCharacter(const GameObject* object);
	void MoveCharacter(PhysicsCharacter& character, const float3& displacement, float delta);

	JPH::PhysicsSystem& GetSystem() { return system; }
	JPH::BodyInterface& GetBodies() { return system.GetBodyInterfaceNoLock(); }
	JPH::TempAllocator& GetAllocator();
	PhysicsContacts& GetContacts() { return contacts; }

private:
	// What an object inherits from its parents while the scene is visited.
	struct Context
	{
		PhysicsBody* body = nullptr;
		float4x4 relative = float4x4::identity;
		Quat relativeRotation = Quat::identity, rotation = Quat::identity;
		float4x4 parent = float4x4::identity;
	};

	void Visit(GameObject* object, Context context);
	PhysicsBody& Track(PhysicsBody& body, GameObject* object, PhysicsBodyKind kind, const float4x4& world, const Context& context);
	void AddColliders(PhysicsBody& body, GameObject* object, const Context& context);
	void AddCollider(PhysicsBody& body, GameObject* object, const ColliderSettings& settings, const Meshe* mesh, const PhysicsCollider& place);
	void TrackCharacter(GameObject* object, const float4x4& world, const Context& context);

	// Null unless the body is the capsule of a character.
	PhysicsCharacter* FindCapsule(const PhysicsBody& body);
	JPH::Vec3 FindPosition(const PhysicsBody& body);
	void UpdateBody(PhysicsBody& body);
	void CreateBody(PhysicsBody& body);
	void DestroyBody(PhysicsBody& body);
	void ApplyBodySettings(PhysicsBody& body);
	void WakeNeighbours(const PhysicsBody& body);
	void WarnAboutMesh(const PhysicsBody& body);

	void PushMotion(PhysicsBody& body, float delta);
	void PullMotion(PhysicsBody& body);
	void WritePose(PhysicsBody& body, const PhysicsPose& pose);
	void WritePoses(float blend, bool exact);

	GameObject* root;
	bool dirty = true, simulating = false;
	unsigned generation = 0;
	size_t order = 0, created = 0;

	// The Jolt types must outlive every member below.
	JoltUtilities::Library library;
	PhysicsFilter filter;
	PhysicsShapes shapes;
	PhysicsContacts contacts;
	std::unique_ptr<JPH::TempAllocator> allocator;
	std::unique_ptr<JPH::JobSystem> jobs;
	JPH::PhysicsSystem system;
	PhysicsJoints joints{*this};

	std::unordered_map<const GameObject*, PhysicsBody> bodies;
	std::unordered_map<const GameObject*, PhysicsCharacter> characters;
	// Scene order, parents first. Creating bodies in this order keeps runs repeatable.
	std::vector<PhysicsBody*> sequence;
	std::set<uint32_t> warned;
	bool reportedLimit = false;
};
