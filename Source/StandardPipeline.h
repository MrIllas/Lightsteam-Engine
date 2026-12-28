#pragma once

#include "RenderPipeline.h"

// Full-resolution 3D with optional multisampling.
class StandardPipeline : public RenderPipeline
{
public:
	int Samples(const CameraOptions& options) const override;
	void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth) const override;
};
