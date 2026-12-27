#include "MathGeoLibUtilities.h"
#include <cmath>

AABB MathGeoLibUtilities::AffineBounds(const AABB& local, const float4x4& world)
{
	// A nonuniformly scaled parent and a rotated child can introduce shear.
	// Sum the absolute projections of all three local axes onto each world axis.
	const auto center = world.TransformPos(local.CenterPoint());
	const auto half = local.HalfSize();
	float3 radii;
	for (int axis = 0; axis < 3; ++axis)
	{
		radii[axis] = std::abs(world[axis][0]) * half.x +
			std::abs(world[axis][1]) * half.y + std::abs(world[axis][2]) * half.z;
	}
	return AABB(center - radii, center + radii);
}
