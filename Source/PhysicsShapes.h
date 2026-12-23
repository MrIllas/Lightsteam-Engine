#pragma once
#include "PhysicsBody.h"

#include "MathGeoLib/include/Geometry/AABB.h"

#include <Jolt/Physics/Body/MassProperties.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

#include <unordered_map>

// Turns colliders into Jolt shapes and keeps the expensive mesh shapes for reuse.
class PhysicsShapes
{
public:
	// A single collider shape and its place inside the body.
	struct Part
	{
		JPH::RefConst<JPH::Shape> shape;
		JPH::Vec3 position = JPH::Vec3::sZero();
		JPH::Quat rotation = JPH::Quat::sIdentity();
	};

	struct Result
	{
		JPH::RefConst<JPH::Shape> shape;
		const JPH::CompoundShape* compound = nullptr;
		// The mass distribution of the solid colliders, scaled to the requested mass.
		JPH::MassProperties mass;
	};

	// False when the collider has no geometry to collide with.
	static bool HasGeometry(const ColliderSettings& settings, const Meshe* mesh, const float3& scale);
	Part CreatePart(const PhysicsCollider& collider, bool convex);
	Result CreateBody(const PhysicsBody& body);
	// Forgets the meshes that no body used since the last call.
	void ReleaseUnused();

	static JPH::RefConst<JPH::Shape> CreateBox(const float3& halfExtents);
	static JPH::RefConst<JPH::Shape> CreateCapsule(float radius, float height);

private:
	struct CachedMesh
	{
		const void* vertices = nullptr;
		size_t vertexCount = 0, indexCount = 0;
		AABB bounds;
		JPH::RefConst<JPH::Shape> triangles, hull;
		bool used = false;
	};

	CachedMesh& FindMesh(const Meshe& mesh);
	JPH::RefConst<JPH::Shape> CreateTriangles(const Meshe& mesh);
	JPH::RefConst<JPH::Shape> CreateHull(const Meshe& mesh);
	JPH::RefConst<JPH::Shape> CreatePlate(const Meshe& mesh);

	std::unordered_map<const Meshe*, CachedMesh> meshes;
};
