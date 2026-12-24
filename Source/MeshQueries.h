#pragma once
#include "ScriptAPI.h"
#include <functional>

#include "MathGeoLib/include/Geometry/AABB.h"
#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float3.h"
#include "MathGeoLib/include/Math/float4x4.h"

class GameObject;
struct Meshe;

// Raycasts against visible meshes, which need no colliders.
namespace MeshQueries
{
	struct Hit
	{
		// In units of the ray's direction.
		float distance = 0;
		float3 normal = {0, 0, 0};
		int triangle = -1;
		float2 uv = {0, 0};
	};

	AABB WorldBounds(const AABB& box, const float4x4& world);
	// Tests one triangle in the space of the mesh. The normal faces the ray and is not normalized.
	bool HitTriangle(const Meshe& mesh, size_t triangle, const float3& origin, const float3& direction, Hit& hit);

	void Invalidate();
	bool Occluded(GameObject* root, const float3& from, const float3& to, std::function<bool(GameObject*)> blocks);
	int Cast(GameObject* root, const Scripts::RayQuery& query, const Scripts::RayResult** results);
}
