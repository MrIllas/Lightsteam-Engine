#pragma once

#include "../../RenderPipeline.h"

// Both projections support static texel reprojection. Orthographic cameras can also snap to the world grid.
class PolyxPipeline final : public RenderPipeline
{
public:
	void PlanPost(const Camera& camera, PostSettings& post, float& exposure, float& preExposure) const override;
	bool SharesGrid() const override { return false; }
	void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth, Graphics::Handle vectors) const override;
	void MapView(const Camera& camera, CameraMapping& view) const override;
	bool PrepareScene(const Camera& camera, const CameraMapping& view, const RenderScene& scene, RenderScene& adjusted) const override;
	void AddSources(const Camera& raster, const RenderScene& scene, std::vector<size_t>& visible) const override;
	void DescribeView(Graphics::ViewData& data, const Camera& camera, const RenderScene& scene,
		const float4x4& viewProjection, float2 size) const override;
	bool CutsHoles(const CameraOptions& options) const override;
	void PreparePost(const Camera& camera, const CameraMapping& view, float frameSeconds, bool lens,
		PostSettings& post, Graphics::CameraFinish& finish) const override;
	float4x4 VisualWorld(const Camera& camera, const CameraMapping& view, GameObject* object, const float4x4& world) const override;
	float3 VisualPoint(const CameraMapping& view, float3 point) const override;
};
