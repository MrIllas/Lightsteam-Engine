#pragma once
#include "Graphics.h"

class Camera;

namespace LightClusters
{
	// Prefix of the storage buffer. The compute pass writes cluster spans and indices after it.
	std::vector<uint32_t> Build(const Camera& camera, Graphics::ViewData& view,
		const std::vector<Graphics::LightData>& lights);
}
