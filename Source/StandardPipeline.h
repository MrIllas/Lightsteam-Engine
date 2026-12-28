#pragma once

#include "RenderPipeline.h"

// Forward+ at the selected render scale with optional multisampling.
class StandardPipeline : public RenderPipeline
{
public:
	int Samples(const CameraOptions& options) const override;
	void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth) const override;
};
