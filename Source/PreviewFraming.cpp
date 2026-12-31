#define NOMINMAX
#include "PreviewFraming.h"
#include <algorithm>

PreviewFraming PreviewFraming::Of(const AABB& bounds)
{
	const float3 size = bounds.Size();
	return {bounds.CenterPoint(), std::max({size.x, size.y, size.z, .0001f})};
}
