#include "PhysicsCasts.h"
#include "GameObject.h"
#include "MeshQueries.h"
#include "PhysicsWorld.h"

#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

using JoltUtilities::FromJolt;
using JoltUtilities::ToJolt;

namespace
{
	const PhysicsBody& BodyOf(PhysicsWorld& world, const JPH::BodyID& id)
	{
		return *reinterpret_cast<const PhysicsBody*>(world.GetBodies().GetUserData(id));
	}

	// Accepts the colliders that the caller asked for.
	class QueryFilter final : public JPH::ObjectLayerFilter, public JPH::ShapeFilter
	{
	public:
		QueryFilter(PhysicsWorld& world, int mask, bool triggers) : world(world), mask(unsigned(mask)), triggers(triggers)
		{
		}

		bool ShouldCollide(JPH::ObjectLayer layer) const override
		{
			return PhysicsFilter::IsMixed(layer) || (mask & (1u << PhysicsFilter::EngineLayer(layer)));
		}

		bool ShouldCollide(const JPH::Shape* shape, const JPH::SubShapeID& part) const override
		{
			const PhysicsBody& body = BodyOf(world, mBodyID2);
			if (body.compound && (shape == body.compound || shape == body.shape))
				return true;
			const PhysicsCollider* collider = body.FindCollider(part);
			return collider && (triggers || !collider->settings.trigger) && (mask & (1u << collider->layer));
		}

		bool ShouldCollide(const JPH::Shape*, const JPH::SubShapeID&, const JPH::Shape* shape, const JPH::SubShapeID& part) const override
		{
			return ShouldCollide(shape, part);
		}

	private:
		PhysicsWorld& world;
		unsigned mask;
		bool triggers;
	};

	struct Found
	{
		const PhysicsCollider* collider = nullptr;
		MeshQueries::Hit hit;
		float3 point = {0, 0, 0};
	};

	bool Before(const Found& a, const Found& b)
	{
		if (a.hit.distance != b.hit.distance)
			return a.hit.distance < b.hit.distance;
		return a.collider->order < b.collider->order;
	}

	// Keeps the nearest hit of every collider, or only the nearest one of all.
	class RayCollector final : public JPH::CastRayCollector
	{
	public:
		RayCollector(PhysicsWorld& world, const JPH::RRayCast& ray, float length, float limit, bool nearest)
			: world(world), ray(ray), length(length), limit(limit), nearest(nearest)
		{
		}

		void AddHit(const JPH::RayCastResult& result) override
		{
			const PhysicsBody& body = BodyOf(world, result.mBodyID);
			const PhysicsCollider* collider = body.FindCollider(result.mSubShapeID2);
			if (!collider)
				return;
			Found found{collider};
			found.hit.distance = result.mFraction * length;
			if (collider->settings.shape == "MeshCollider" && !FindTriangle(body, *collider, result, found.hit))
				return;
			if (found.hit.distance > limit)
				return;
			if (found.hit.triangle < 0)
			{
				const JPH::Vec3 point = ray.GetPointOnRay(result.mFraction);
				found.hit.normal =
					FromJolt(world.GetBodies().GetTransformedShape(result.mBodyID).GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
			}
			std::map<const PhysicsCollider*, Found>::iterator it = hits.find(nearest ? nullptr : collider);
			if (it == hits.end())
				hits.emplace(nearest ? nullptr : collider, found);
			else if (Before(found, it->second))
				it->second = found;
			// Equally distant colliders still have to compete for the first place.
			if (nearest)
				UpdateEarlyOutFraction(std::nextafter(hits.begin()->second.hit.distance / length, FLT_MAX));
		}

		std::map<const PhysicsCollider*, Found> hits;

	private:
		// Jolt stores meshes with less precision, so the result comes from the original triangle.
		bool FindTriangle(
			const PhysicsBody& body, const PhysicsCollider& collider, const JPH::RayCastResult& result, MeshQueries::Hit& hit) const
		{
			JPH::SubShapeID part;
			const JPH::Shape* leaf = body.shape->GetLeafShape(result.mSubShapeID2, part);
			if (!leaf || leaf->GetSubType() != JPH::EShapeSubType::Mesh)
				return true;
			// The object can show a pose between two steps, but queries see the simulated one.
			float4x4 inverse = float4x4(body.pose.rotation, body.pose.position) * float4x4(collider.rotation, collider.position) *
				float4x4::Scale(collider.scale, float3::zero);
			if (!inverse.Inverse(1e-8f))
				return true;
			const float3 direction = FromJolt(ray.mDirection) / length;
			const unsigned int triangle = static_cast<const JPH::MeshShape*>(leaf)->GetTriangleUserData(part);
			MeshQueries::Hit exact;
			exact.distance = FLT_MAX;
			if (!MeshQueries::HitTriangle(
					*collider.mesh, triangle, inverse.TransformPos(FromJolt(ray.mOrigin)), inverse.TransformDir(direction), exact))
			{
				hit.triangle = int(triangle);
				hit.normal = FromJolt(world.GetBodies()
						.GetTransformedShape(result.mBodyID)
						.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, ray.GetPointOnRay(result.mFraction)));
				if (hit.normal.Dot(direction) > 0)
					hit.normal = -hit.normal;
				return true;
			}
			inverse.SetTranslatePart(float3::zero);
			exact.normal = inverse.Transposed().TransformDir(exact.normal);
			if (!(exact.normal.LengthSq() > 0))
				return false;
			exact.normal.Normalize();
			hit = exact;
			return true;
		}

		PhysicsWorld& world;
		JPH::RRayCast ray;
		float length, limit;
		bool nearest;
	};

	// Limits endless casts to the size of the world. A power of two keeps distances exact.
	float FindLength(PhysicsWorld& world, const float3& origin, const float3& direction, float distance, float extra)
	{
		const JPH::AABox bounds = world.GetSystem().GetBounds();
		if (!bounds.IsValid())
			return 0;
		const float reach = (FromJolt(bounds.GetCenter()) - origin).Length() + bounds.GetExtent().Length() + extra;
		const float needed = std::min(distance, reach / direction.Length());
		if (!(needed > 0) || !std::isfinite(needed))
			return 0;
		return std::exp2(std::ceil(std::log2(needed)));
	}

	void Store(const std::vector<Found>& found, int capacity, std::vector<Scripts::RayResult>& results)
	{
		for (const Found& match : found)
		{
			if (int(results.size()) == capacity)
				break;
			const MeshQueries::Hit& hit = match.hit;
			const float3& point = match.point;
			results.push_back({match.collider->identity->objectId.c_str(), match.collider->identity->instanceId.c_str(), hit.distance,
				{point.x, point.y, point.z}, {hit.normal.x, hit.normal.y, hit.normal.z}, {hit.uv.x, hit.uv.y}, hit.triangle});
		}
	}

	JPH::RefConst<JPH::Shape> CreateShape(const Scripts::ShapeQuery& query, JPH::Vec3& position, JPH::Quat& rotation)
	{
		const float3 start(query.start), end(query.end);
		position = ToJolt(start);
		rotation = JPH::Quat::sIdentity();
		if (query.shape == Scripts::ShapeQuery::Box)
		{
			rotation = ToJolt(Quat(query.rotation[0], query.rotation[1], query.rotation[2], query.rotation[3]).Normalized());
			return PhysicsShapes::CreateBox(float3(query.halfExtents));
		}
		if (query.shape == Scripts::ShapeQuery::Sphere)
			return PhysicsShapes::CreateCapsule(query.radius, 0);
		const float3 along = end - start;
		const float length = along.Length();
		position = ToJolt((start + end) * 0.5f);
		if (length > 0)
			rotation = JPH::Quat::sFromTo(JPH::Vec3::sAxisY(), ToJolt(along / length));
		return PhysicsShapes::CreateCapsule(query.radius, length + query.radius * 2);
	}

	void FindOverlaps(
		PhysicsWorld& world, const JPH::Shape& shape, const JPH::Mat44& place, const QueryFilter& filter, std::vector<Found>& found)
	{
		JPH::CollideShapeSettings settings;
		settings.mActiveEdgeMode = JPH::EActiveEdgeMode::CollideWithAll;
		settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
		JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
		world.GetSystem().GetNarrowPhaseQueryNoLock().CollideShape(
			&shape, JPH::Vec3::sOne(), place, settings, JPH::RVec3::sZero(), collector, {}, filter, {}, filter);
		std::set<const PhysicsCollider*> seen;
		for (JPH::CollideShapeResult& hit : collector.mHits)
		{
			const PhysicsCollider* collider = BodyOf(world, hit.mBodyID2).FindCollider(hit.mSubShapeID2);
			if (collider && seen.insert(collider).second)
				found.push_back({collider});
		}
	}

	void FindMoving(PhysicsWorld& world, const JPH::Shape& shape, const JPH::Mat44& place, const Scripts::ShapeQuery& query,
		const QueryFilter& filter, std::vector<Found>& found)
	{
		const float3 direction(query.direction);
		const float size = shape.GetLocalBounds().GetExtent().Length();
		const float length = FindLength(world, FromJolt(place.GetTranslation()), direction, query.distance, size);
		if (!(length > 0))
			return;
		JPH::ShapeCastSettings settings;
		settings.mActiveEdgeMode = JPH::EActiveEdgeMode::CollideWithAll;
		settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
		JPH::AllHitCollisionCollector<JPH::CastShapeCollector> collector;
		const JPH::RShapeCast cast(&shape, JPH::Vec3::sOne(), place, ToJolt(direction) * length);
		world.GetSystem().GetNarrowPhaseQueryNoLock().CastShape(cast, settings, JPH::RVec3::sZero(), collector, {}, filter, {}, filter);

		std::map<const PhysicsCollider*, Found> nearest;
		std::set<const PhysicsCollider*> overlapping;
		for (JPH::ShapeCastResult& hit : collector.mHits)
		{
			const PhysicsCollider* collider = BodyOf(world, hit.mBodyID2).FindCollider(hit.mSubShapeID2);
			if (!collider)
				continue;
			// Like Unity, a cast never reports what it already touches at the start.
			if (hit.mFraction <= 0)
				overlapping.insert(collider);
			Found next{collider};
			next.hit.distance = hit.mFraction * length;
			next.hit.normal = -FromJolt(hit.mPenetrationAxis).Normalized();
			next.point = FromJolt(hit.mContactPointOn2);
			if (next.hit.distance > query.distance)
				continue;
			std::pair<std::map<const PhysicsCollider*, Found>::iterator, bool> itPair = nearest.try_emplace(collider, next);
			std::map<const PhysicsCollider*, Found>::iterator& it = itPair.first;
			bool& added = itPair.second;
			if (!added && Before(next, it->second))
				it->second = next;
		}
		for (std::pair<const PhysicsCollider* const, Found>& colliderEntry : nearest)
		{
			const PhysicsCollider* const& collider = colliderEntry.first;
			Found& hit = colliderEntry.second;
			if (!overlapping.contains(collider))
				found.push_back(hit);
		}
	}
}

void PhysicsCasts::Ray(PhysicsWorld& world, const Scripts::RayQuery& query, std::vector<Scripts::RayResult>& results)
{
	const float3 origin(query.origin), direction(query.direction);
	const float length = FindLength(world, origin, direction, query.distance, 1);
	if (!(length > 0))
		return;
	const JPH::RRayCast ray(ToJolt(origin), ToJolt(direction) * length);
	JPH::RayCastSettings settings;
	settings.mTreatConvexAsSolid = false;
	settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
	const QueryFilter filter(world, query.mask, query.triggers != 0);
	RayCollector collector(world, ray, length, query.distance, query.capacity == 1);
	world.GetSystem().GetNarrowPhaseQueryNoLock().CastRay(ray, settings, collector, {}, filter, {}, filter);

	std::vector<Found> found;
	for (std::pair<const PhysicsCollider* const, Found>& colliderEntry : collector.hits)
	{
		Found& hit = colliderEntry.second;
		found.push_back(hit);
		found.back().point = origin + direction * hit.hit.distance;
	}
	std::ranges::sort(found, Before);
	Store(found, query.capacity, results);
}

void PhysicsCasts::Shape(PhysicsWorld& world, const Scripts::ShapeQuery& query, std::vector<Scripts::RayResult>& results)
{
	JPH::Vec3 position;
	JPH::Quat rotation;
	const JPH::RefConst<JPH::Shape> shape = CreateShape(query, position, rotation);
	const JPH::Mat44 place = JPH::Mat44::sRotationTranslation(rotation, position);
	const QueryFilter filter(world, query.mask, query.triggers != 0);
	std::vector<Found> found;
	if (query.moves)
		FindMoving(world, *shape, place, query, filter, found);
	else
		FindOverlaps(world, *shape, place, filter, found);
	std::ranges::sort(found, Before);
	Store(found, query.capacity, results);
}
