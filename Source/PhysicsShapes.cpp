#include "PhysicsShapes.h"
#include "GameObject.h"
#include "Tools/JoltUtilities.h"
#include "MeshRenderer.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

using JoltUtilities::ToJolt;

namespace
{
	constexpr float smallestSize = 1e-5f;
	// A flat mesh has no volume, so its hull is a plate with this half thickness.
	constexpr float thinnestPlate = 0.005f;

	float3 Absolute(const float3& value)
	{
		return {std::abs(value.x), std::abs(value.y), std::abs(value.z)};
	}

	float3 Multiply(const float3& a, const float3& b)
	{
		return {a.x * b.x, a.y * b.y, a.z * b.z};
	}

	// Combines the solid parts only, because triggers have no mass.
	bool FindMass(const PhysicsBody& body, const std::vector<PhysicsShapes::Part>& parts, JPH::MassProperties& mass, JPH::Vec3& center)
	{
		std::vector<JPH::MassProperties> solids(parts.size());
		float total = 0;
		center = JPH::Vec3::sZero();
		for (size_t i = 0; i < parts.size(); ++i)
		{
			if (body.colliders[i].settings.trigger)
				continue;
			solids[i] = parts[i].shape->GetMassProperties();
			total += solids[i].mMass;
			center += solids[i].mMass * (parts[i].position + parts[i].rotation * parts[i].shape->GetCenterOfMass());
		}
		if (!(total > 0))
			return false;
		center /= total;

		mass.mMass = total;
		mass.mInertia = JPH::Mat44::sZero();
		for (size_t i = 0; i < parts.size(); ++i)
		{
			if (body.colliders[i].settings.trigger)
				continue;
			JPH::MassProperties& solid = solids[i];
			solid.Rotate(JPH::Mat44::sRotation(parts[i].rotation));
			solid.Translate(parts[i].position + parts[i].rotation * parts[i].shape->GetCenterOfMass() - center);
			mass.mInertia += solid.mInertia;
		}
		mass.mInertia.SetColumn4(3, JPH::Vec4(0, 0, 0, 1));
		return true;
	}
}

bool PhysicsPose::operator==(const PhysicsPose& other) const
{
	return position.x == other.position.x && position.y == other.position.y && position.z == other.position.z &&
		rotation.x == other.rotation.x && rotation.y == other.rotation.y && rotation.z == other.rotation.z && rotation.w == other.rotation.w;
}

const PhysicsCollider* PhysicsBody::FindCollider(const JPH::SubShapeID& id) const
{
	if (colliders.empty())
		return nullptr;
	if (!compound)
		return &colliders.front();
	JPH::SubShapeID remainder;
	const unsigned int index = compound->GetSubShapeIndexFromID(id, remainder);
	return index < colliders.size() ? &colliders[index] : nullptr;
}

bool PhysicsShapes::HasGeometry(const ColliderSettings& settings, const Meshe* mesh, const float3& scale)
{
	if (!scale.IsFinite() || Absolute(scale).MinElement() < smallestSize)
		return false;
	return settings.shape != "MeshCollider" || (mesh && mesh->vertices.size() >= 3 && mesh->indices.size() >= 3);
}

JPH::RefConst<JPH::Shape> PhysicsShapes::CreateBox(const float3& halfExtents)
{
	const float3 half = halfExtents.Max(float3(smallestSize, smallestSize, smallestSize));
	const float radius = std::min(JPH::cDefaultConvexRadius, half.MinElement() * 0.2f);
	return new JPH::BoxShape(ToJolt(half), radius);
}

JPH::RefConst<JPH::Shape> PhysicsShapes::CreateCapsule(float radius, float height)
{
	radius = std::max(radius, smallestSize);
	const float halfCylinder = height * 0.5f - radius;
	if (halfCylinder <= smallestSize)
		return new JPH::SphereShape(radius);
	return new JPH::CapsuleShape(halfCylinder, radius);
}

PhysicsShapes::Part PhysicsShapes::CreatePart(const PhysicsCollider& collider, bool convex)
{
	const ColliderSettings& settings = collider.settings;
	const float3 scale = Absolute(collider.scale);
	Part part;
	part.rotation = ToJolt(collider.rotation);
	if (settings.shape == "MeshCollider")
	{
		PhysicsShapes::CachedMesh& cached = FindMesh(*collider.mesh);
		JPH::RefConst<JPH::Shape>& shape = convex ? cached.hull : cached.triangles;
		if (!shape)
			shape = convex ? CreateHull(*collider.mesh) : CreateTriangles(*collider.mesh);
		part.position = ToJolt(collider.position);
		part.shape = shape;
		if (!collider.scale.Equals(float3::one, 0))
			part.shape = new JPH::ScaledShape(shape, ToJolt(collider.scale));
		return part;
	}
	part.position = ToJolt(collider.position + collider.rotation.Transform(Multiply(collider.scale, settings.center)));
	if (settings.shape == "BoxCollider")
		part.shape = CreateBox(Multiply(scale, settings.size) * 0.5f);
	else if (settings.shape == "SphereCollider")
		part.shape = new JPH::SphereShape(std::max(settings.radius * scale.MaxElement(), smallestSize));
	else
	{
		const int axis = settings.direction;
		const float side = std::max(scale[(axis + 1) % 3], scale[(axis + 2) % 3]);
		part.shape = CreateCapsule(settings.radius * side, settings.height * scale[axis]);
		// Jolt capsules stand along Y.
		if (axis == 0)
			part.rotation = part.rotation * JPH::Quat::sRotation(JPH::Vec3::sAxisZ(), -0.5f * JPH::JPH_PI);
		if (axis == 2)
			part.rotation = part.rotation * JPH::Quat::sRotation(JPH::Vec3::sAxisX(), 0.5f * JPH::JPH_PI);
	}
	return part;
}

PhysicsShapes::Result PhysicsShapes::CreateBody(const PhysicsBody& body)
{
	Result result;
	const bool dynamic = body.kind == PhysicsBodyKind::Dynamic;
	std::vector<Part> parts;
	parts.reserve(body.colliders.size());
	for (const PhysicsCollider& collider : body.colliders)
	{
		parts.push_back(CreatePart(collider, dynamic || collider.settings.convex));
	}

	const bool triggers = std::ranges::any_of(body.colliders, [](const PhysicsCollider& collider)
	{
		return collider.settings.trigger;
	});
	if (parts.empty())
		result.shape = new JPH::EmptyShape();
	else if (parts.size() == 1)
	{
		PhysicsShapes::Part& part = parts.front();
		const bool moved = part.position != JPH::Vec3::sZero() || part.rotation != JPH::Quat::sIdentity();
		result.shape = moved ? new JPH::RotatedTranslatedShape(part.position, part.rotation, part.shape) : part.shape;
	}
	else
	{
		JPH::StaticCompoundShapeSettings settings;
		for (PhysicsShapes::Part& part : parts)
		{
			settings.AddShape(part.position, part.rotation, part.shape);
		}
		JPH::Result<JPH::Ref<JPH::Shape>> created = settings.Create();
		if (created.HasError())
			throw std::runtime_error(created.GetError().c_str());
		result.shape = created.Get();
		result.compound = static_cast<const JPH::CompoundShape*>(result.shape.GetPtr());
	}
	if (body.kind == PhysicsBodyKind::Static)
		return result;

	const float mass = body.settings.mass;
	JPH::Vec3 center = JPH::Vec3::sZero();
	if (!dynamic || !FindMass(body, parts, result.mass, center))
	{
		// Bodies without solid colliders turn like a one metre box.
		result.mass.SetMassAndInertiaOfSolidBox(JPH::Vec3::sReplicate(1), 1);
	}
	else if (triggers && !center.IsClose(result.shape->GetCenterOfMass(), 1e-10f))
	{
		result.shape = new JPH::OffsetCenterOfMassShape(result.shape, center - result.shape->GetCenterOfMass());
	}
	result.mass.ScaleToMass(mass);
	return result;
}

PhysicsShapes::CachedMesh& PhysicsShapes::FindMesh(const Meshe& mesh)
{
	PhysicsShapes::CachedMesh& cached = meshes[&mesh];
	const void* vertices = mesh.vertices.data();
	const bool same = cached.vertices == vertices && cached.vertexCount == mesh.vertices.size() && cached.indexCount == mesh.indices.size() &&
		!std::memcmp(&cached.bounds, &mesh.localAABB, sizeof(AABB));
	if (!same)
	{
		cached = {};
		cached.vertices = vertices;
		cached.vertexCount = mesh.vertices.size();
		cached.indexCount = mesh.indices.size();
		cached.bounds = mesh.localAABB;
	}
	cached.used = true;
	return cached;
}

JPH::RefConst<JPH::Shape> PhysicsShapes::CreateTriangles(const Meshe& mesh)
{
	JPH::VertexList vertices;
	vertices.reserve(JPH::uint(mesh.vertices.size()));
	for (const Vertex& vertex : mesh.vertices)
	{
		vertices.push_back(JPH::Float3(vertex.position.x, vertex.position.y, vertex.position.z));
	}
	JPH::IndexedTriangleList triangles;
	triangles.reserve(JPH::uint(mesh.indices.size() / 3));
	for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
	{
		const unsigned int a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
		if (std::max({a, b, c}) >= mesh.vertices.size())
			continue;
		triangles.push_back(JPH::IndexedTriangle(a, b, c, 0, JPH::uint(i / 3)));
	}
	JPH::MeshShapeSettings settings(std::move(vertices), std::move(triangles));
	// Query hits report the triangle's index in the original mesh.
	settings.mPerTriangleUserData = true;
	JPH::Result<JPH::Ref<JPH::Shape>> created = settings.Create();
	if (created.IsValid())
		return created.Get();
	LOG(LOG_TYPE::ATTENTION, "Mesh collider without usable triangles: %s", created.GetError().c_str());
	return CreatePlate(mesh);
}

JPH::RefConst<JPH::Shape> PhysicsShapes::CreateHull(const Meshe& mesh)
{
	const float3 half = mesh.localAABB.HalfSize();
	if (half.MinElement() >= thinnestPlate * 0.1f)
	{
		JPH::Array<JPH::Vec3> points;
		points.reserve(JPH::uint(mesh.vertices.size()));
		for (const Vertex& vertex : mesh.vertices)
		{
			points.push_back(ToJolt(vertex.position));
		}
		JPH::ConvexHullShapeSettings settings(points, std::min(JPH::cDefaultConvexRadius, half.MinElement() * 0.2f));
		JPH::Result<JPH::Ref<JPH::Shape>> created = settings.Create();
		if (created.IsValid())
			return created.Get();
	}
	return CreatePlate(mesh);
}

JPH::RefConst<JPH::Shape> PhysicsShapes::CreatePlate(const Meshe& mesh)
{
	JPH::RefConst<JPH::Shape> box = CreateBox(mesh.localAABB.HalfSize().Max(thinnestPlate));
	return new JPH::RotatedTranslatedShape(ToJolt(mesh.localAABB.CenterPoint()), JPH::Quat::sIdentity(), box);
}

void PhysicsShapes::ReleaseUnused()
{
	std::erase_if(meshes, [](std::pair<const Meshe* const, PhysicsShapes::CachedMesh>& item)
	{
		return !std::exchange(item.second.used, false);
	});
}
