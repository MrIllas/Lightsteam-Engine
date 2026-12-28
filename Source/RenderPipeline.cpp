#include "RenderPipeline.h"
#include "StandardPipeline.h"
#include "PolyxPipeline.h"

const RenderPipeline& RenderPipeline::For(RenderProfile profile)
{
	static const StandardPipeline standard;
	static const PolyxPipeline polyx;
	if (profile == RenderProfile::Polyx) return polyx;
	return standard;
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

void RenderPipeline::PreparePost(const CameraMapping&, PostSettings&) const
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
