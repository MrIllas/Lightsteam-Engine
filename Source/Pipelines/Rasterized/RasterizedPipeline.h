#pragma once

#include "../Shared/Forward3D.h"

class RasterizedPipeline final : public Forward3D
{
public:
	void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth, Graphics::Handle vectors) const override;
};
