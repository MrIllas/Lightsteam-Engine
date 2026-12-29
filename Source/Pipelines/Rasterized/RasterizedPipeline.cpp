#include "RasterizedPipeline.h"

void RasterizedPipeline::Draw(Camera&, Camera& raster, float2 size, const RenderScene&, const RenderScene& scene,
	const std::vector<size_t>& visible, bool depth, Graphics::Handle) const
{
	Renderer::Draw(raster, size, scene, visible, depth);
}
