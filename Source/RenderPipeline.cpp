#include "RenderPipeline.h"
#if !defined(LIGHTSTEAM_PLAYER_PIPELINE) || defined(LIGHTSTEAM_PLAYER_RASTERIZED)
#include "Pipelines/Rasterized/RasterizedPipeline.h"
#endif
#if LIGHTSTEAM_HAS_RAYS
#include "Pipelines/RayTracing/RayTracingPipeline.h"
#endif
#if LIGHTSTEAM_HAS_POLYX
#include "Pipelines/Polyx/PolyxPipeline.h"
#endif

#include <stdexcept>

const RenderPipeline& RenderPipeline::For(GraphicsPipeline pipeline)
{
	switch (pipeline)
	{
#if !defined(LIGHTSTEAM_PLAYER_PIPELINE) || defined(LIGHTSTEAM_PLAYER_RASTERIZED)
		case GraphicsPipeline::Rasterized:
		{
			static const RasterizedPipeline rasterized;
			return rasterized;
		}
#endif
#if LIGHTSTEAM_HAS_RAYS
		case GraphicsPipeline::RayTracing:
		{
			static const RayTracingPipeline rayTracing;
			return rayTracing;
		}
#endif
#if LIGHTSTEAM_HAS_POLYX
		case GraphicsPipeline::Polyx:
		{
			static const PolyxPipeline polyx;
			return polyx;
		}
#endif
		default:
			throw std::runtime_error("Rendering pipeline unavailable in this player.");
	}
}

RenderPipeline::LightingInput RenderPipeline::LightingFor(const Camera&) const
{
	return LightingInput::None;
}

void RenderPipeline::PrepareLighting(Camera& camera, const RenderScene&, Graphics::ViewData&, Graphics::SceneInputs&, Graphics::Handle) const
{
	camera.stats.rayShadowsActive = false;
	camera.stats.rayGIActive = false;
	camera.stats.rayReflectionsActive = false;
	camera.rayHistory.reset();
}

void RenderPipeline::MapView(const Camera&, CameraMapping&) const
{
}

bool RenderPipeline::PrepareScene(const Camera&, const CameraMapping&, const RenderScene&, RenderScene&) const
{
	return false;
}

void RenderPipeline::AddSources(const Camera&, const RenderScene&, std::vector<size_t>&) const
{
}

void RenderPipeline::DescribeView(Graphics::ViewData&, const Camera&, const RenderScene&, const float4x4&, float2) const
{
}

bool RenderPipeline::CutsHoles(const CameraOptions&) const
{
	return false;
}

void RenderPipeline::PreparePost(const Camera&, const CameraMapping&, float, bool, PostSettings&, Graphics::CameraFinish&) const
{
}

float4x4 RenderPipeline::VisualWorld(const Camera&, const CameraMapping&, GameObject*, const float4x4& world) const
{
	return world;
}

float3 RenderPipeline::VisualPoint(const CameraMapping&, float3 point) const
{
	return point;
}
