#include "RayTracingPipeline.h"
#include "RayLighting.h"
#include "../../PlayerAPI.h"

void RayTracingPipeline::Draw(Camera& owner, Camera& raster, float2 size, const RenderScene&, const RenderScene& scene,
	const std::vector<size_t>& visible, bool depth, Graphics::Handle vectors) const
{
	raster.rayHistory = std::move(owner.rayHistory);
	if (raster.rayHistory)
		raster.rayHistory->vectors = vectors;
	Renderer::Draw(raster, size, scene, visible, depth);
	if (raster.rayHistory)
		raster.rayHistory->vectors = 0;
	owner.rayHistory = std::move(raster.rayHistory);
}

RenderPipeline::LightingInput RayTracingPipeline::LightingFor(const Camera& camera) const
{
	if (!RayLighting::Requested(camera))
		return LightingInput::None;
	const RayQuality& rays = PlayerAPI::GetSettings().graphics.Active().rays;
	return rays.rayReflections ? LightingInput::Surface : LightingInput::Depth;
}

void RayTracingPipeline::PrepareLighting(
	Camera& camera, const RenderScene& scene, Graphics::ViewData& view, Graphics::SceneInputs& inputs, Graphics::Handle depth) const
{
	if (depth)
	{
		Graphics::GpuTimer timer("rayQueries");
		inputs.rays = RayLighting::Render(camera, scene, view, depth);
	}
	if (!inputs.rays)
		camera.rayHistory.reset();
	camera.stats.rayShadowsActive = inputs.rays && view.rayLights[0] != 0;
	camera.stats.rayGIActive = inputs.rays && view.raySettings[2] > 0;
	camera.stats.rayReflectionsActive = inputs.rays && view.raySettings[3] > 0;
}
