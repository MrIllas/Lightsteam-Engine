#pragma once
#include "MathGeoLib/include/Math/float4x4.h"
#include "MathGeoLib/include/Math/Quat.h"
#include "MathGeoLib/include/Geometry/AABB.h"

namespace MathGeoLibUtilities
{
	bool EqualExact(const float3& a, const float3& b);
	Quat FromEulerDegrees(const float3& degrees);
	float3 ToEulerDegrees(const Quat& orientation);
	// Reflect across the YZ plane. This converts between right-handed model files and the left-handed engine.
	float3 MirrorX(const float3& vector);
	Quat MirrorX(const Quat& rotation);
	float4x4 MirrorX(const float4x4& matrix);
	AABB AffineBounds(const AABB& local, const float4x4& world);
}
