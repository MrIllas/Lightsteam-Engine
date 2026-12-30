#include "MathGeoLibUtilities.h"
#include "MathGeoLib/include/Math/MathFunc.h"
#include <cmath>

Quat MathGeoLibUtilities::FromEulerDegrees(const float3& degrees)
{
	// With column vectors Y * X * Z applies roll, then pitch, then yaw.
	const auto angles = math::DegToRad(degrees);
	return Quat::FromEulerYXZ(angles.y, angles.x, angles.z);
}

float3 MathGeoLibUtilities::ToEulerDegrees(const Quat& orientation)
{
	// Match Quaternion.ToEulerAngles. Float matrix entries lose yaw and roll near vertical.
	const auto q = orientation.Normalized();
	const double x = q.x, y = q.y, z = q.z, w = q.w;
	const double forwardX = 2 * (x * z + w * y);
	const double forwardY = 2 * (y * z - w * x);
	const double forwardZ = w * w + z * z - x * x - y * y;
	const double horizontal = std::hypot(forwardX, forwardZ);
	// At a vertical pitch, yaw and roll share an axis. Keep the turn in yaw.
	if (horizontal < 1e-6)
	{
		const double yaw = std::atan2(2 * (w * y - x * z), w * w + x * x - y * y - z * z);
		return float3(forwardY < 0 ? 90.f : -90.f, math::RadToDeg(float(yaw)), 0);
	}
	const double pitch = std::atan2(-forwardY, horizontal);
	const double yaw = std::atan2(forwardX, forwardZ);
	const double roll = std::atan2(2 * (x * y + w * z), w * w + y * y - x * x - z * z);
	return math::RadToDeg(float3(float(pitch), float(yaw), float(roll)));
}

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
