#include "StandardPipeline.h"

int StandardPipeline::Samples(const CameraOptions& options) const
{
	return options.fxaa ? 1 : options.samples;
}

void StandardPipeline::Draw(Camera& owner, Camera& raster, float2 size, const RenderScene&, const RenderScene& scene,
	const std::vector<size_t>& visible, bool depth) const
{
	// A camera that leaves Polyx no longer needs its texel probe.
	owner.probe.reset();
	Renderer::Draw(raster, size, scene, visible, depth);
}
