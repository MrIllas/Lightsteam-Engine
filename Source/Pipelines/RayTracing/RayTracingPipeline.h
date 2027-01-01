#pragma once

#include "../Shared/Forward3D.h"

class RayTracingPipeline final : public Forward3D
{
public:
	void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth, Graphics::Handle vectors) const override;
	LightingInput LightingFor(const Camera& camera) const override;
	void PrepareLighting(Camera& camera, const RenderScene& scene, Graphics::ViewData& view, Graphics::SceneInputs& inputs,
		Graphics::Handle depth) const override;
};
