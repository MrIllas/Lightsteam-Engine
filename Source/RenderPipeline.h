#pragma once

#include "Renderer.h"

// The work that differs between render profiles. Culling, lights, shadows, camera stacks and
// GPU resources stay in the shared renderer. A pipeline has no state, so cameras with different
// profiles can draw in the same frame. History that spans frames stays on the Camera.
class RenderPipeline
{
public:
	virtual ~RenderPipeline() = default;

	static const RenderPipeline& For(RenderProfile profile);

	// Samples per pixel for the camera's request.
	virtual int Samples(const CameraOptions& options) const = 0;
	// The probe sees world geometry. Screen passes use the same items with per-view poses and LODs.
	virtual void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth) const = 0;

	// The steps below keep the full-resolution view and the shared scene unless a pipeline overrides them.

	// Receives a lens that fills the output at full resolution.
	virtual void MapView(const Camera& camera, CameraMapping& view) const;
	// Returns true after filling adjusted with this view's own copy of the scene.
	virtual bool PrepareScene(const Camera& camera, const CameraMapping& view, const RenderScene& scene, RenderScene& adjusted) const;
	// Adds the meshes that this view samples outside its lens.
	virtual void AddSources(const Camera& raster, const RenderScene& scene, std::vector<size_t>& visible) const;
	virtual void DescribeView(Graphics::ViewData& data, const Camera& camera, const RenderScene& scene,
		const float4x4& viewProjection, float2 size) const;
	// Ink needs a mask to keep lines off the edges of these holes.
	virtual bool CutsHoles(const CameraOptions& options) const;
	virtual void PreparePost(const CameraMapping& view, PostSettings& post) const;

	// Where a view shows something drawn outside the mesh list. Neither changes the simulation.

	// World canvases and screen anchors follow the object's visual pose.
	virtual float4x4 VisualWorld(const Camera& camera, const CameraMapping& view, GameObject* object, const float4x4& world) const;
	virtual float3 VisualPoint(const CameraMapping& view, float3 point) const;
};
