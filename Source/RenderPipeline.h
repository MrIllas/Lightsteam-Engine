#pragma once

#include "Renderer.h"

// Culling, lights, shadows, camera stacks and GPU resources stay in the shared
// renderer. Pipelines are stateless. Each camera owns its own history.
class RenderPipeline
{
public:
	virtual ~RenderPipeline() = default;

	static const RenderPipeline& For(GraphicsPipeline pipeline);

	// Choose the exposure and keep only the post effects that the pipeline draws. The image is
	// stored with preExposure applied, and the display pass removes it.
	virtual void PlanPost(const Camera& camera, PostSettings& post, float& exposure, float& preExposure) const = 0;
	// A Preserve overlay with the same area can draw into the sample grid of the view below it.
	virtual bool SharesGrid() const = 0;
	// The probe sees world geometry. Screen passes use the same items with per-view poses and LODs.
	virtual void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth, Graphics::Handle vectors) const = 0;

	// Additional lighting can reuse the Forward+ visibility prepass. A surface capture also records normals and roughness.
	enum class LightingInput { None, Depth, Surface };
	virtual LightingInput LightingFor(const Camera& camera) const;
	virtual void PrepareLighting(Camera& camera, const RenderScene& scene, Graphics::ViewData& view,
		Graphics::SceneInputs& inputs, Graphics::Handle depth) const;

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
	// Effects that depend on the finished view. Lens is false when overlays of other cameras are part of the image.
	virtual void PreparePost(const Camera& camera, const CameraMapping& view, float frameSeconds, bool lens,
		PostSettings& post, Graphics::CameraFinish& finish) const;

	// Where a view shows something drawn outside the mesh list. Neither changes the simulation.

	// World canvases and screen anchors follow the object's visual pose.
	virtual float4x4 VisualWorld(const Camera& camera, const CameraMapping& view, GameObject* object, const float4x4& world) const;
	virtual float3 VisualPoint(const CameraMapping& view, float3 point) const;
};
