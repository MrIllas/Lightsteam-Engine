#pragma once
#include "MathGeoLib/include/Math/float4x4.h"
#include "MathGeoLib/include/Geometry/AABB.h"

namespace MathGeoLibUtilities
{
	AABB AffineBounds(const AABB& local, const float4x4& world);
}
