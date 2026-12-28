#pragma once

#include "RenderPipeline.h"

// Pixel art from 3D. Orthographic cameras draw to a grid that snaps to the world.
// Perspective cameras draw to a low-resolution grid or reproject a static texel probe.
class PolyxPipeline : public RenderPipeline
{
public:
	int Samples(const CameraOptions& options) const override;
	void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth) const override;
	void MapView(const Camera& camera, CameraMapping& view) const override;
	bool PrepareScene(const Camera& camera, const CameraMapping& view, const RenderScene& scene, RenderScene& adjusted) const override;
	void AddSources(const Camera& raster, const RenderScene& scene, std::vector<size_t>& visible) const override;
	void DescribeView(Graphics::ViewData& data, const Camera& camera, const RenderScene& scene,
		const float4x4& viewProjection, float2 size) const override;
	bool CutsHoles(const CameraOptions& options) const override;
	void PreparePost(const CameraMapping& view, PostSettings& post) const override;
	float4x4 VisualWorld(const Camera& camera, const CameraMapping& view, GameObject* object, const float4x4& world) const override;
	float3 VisualPoint(const CameraMapping& view, float3 point) const override;
};
