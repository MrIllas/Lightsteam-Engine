#pragma once

#include "ComponentReflectionProbe.h"
#include "Renderer.h"

#include <memory>
#include <vector>

class CameraAsset;
class Material;
struct MaterialDraw;

// Draws one view of a scene into the bound target. The steps share the view data, the scene inputs
// and the draw queues. Renderer::Draw creates a pass for each view, probe face and reflection capture.
class ForwardPass
{
public:
	ForwardPass(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible, bool depth);
	void Draw(bool includeEmitters);

private:
	// A surface or particle that waits for the opaque scene.
	struct Call
	{
		const RenderItem* item;
		std::shared_ptr<Material> material;
		ComponentParticleEmitter* emitter;
		int layer, order;
		float distance;
		size_t index; // Visible item or particle in this emitter.
	};
	enum class SurfaceDraw
	{
		Material,
		Receiver,
		Projector
	};

	void PrepareSky();
	void PrepareWorld();
	Graphics::Handle PrepareVisibility(bool needDepth, bool captureSurface);
	void SelectProbes();
	void UseProbes(const ReflectionSet::Pair& selected);
	void BindProbes(size_t index);
	void BindView(bool resume = true);
	bool HasMedium() const;

	void DrawSurface(const RenderItem& item, const MaterialDraw& prepared, SurfaceDraw mode = SurfaceDraw::Material);
	void ReplayReceiver(size_t index);
	void DrawOpaque();
	void QueueSurface(size_t index, std::shared_ptr<Material> material, bool projector);
	void QueueEmitters();
	void FindSceneReads();
	void DiffuseSubsurface();
	bool PrepareScreenReflections();
	void ReflectScreen();
	void ProjectDecals();
	void ProjectDecal(const Call& decal);
	void DrawMedium();
	void CaptureOpaque();
	void DrawTransparent();
	void DrawWireframe();
	size_t DrawInstances(size_t first, Material& material);
	Graphics::Handle OcclusionDepth(bool captureSurface);
	float SightDistance(const float3& center) const;
	static bool Before(const Call& a, const Call& b);

	Camera& camera;
	const float2 size;
	const RenderScene& scene;
	const std::vector<size_t>& visible;
	const bool depth;
	const bool standard;

	Graphics::ViewData view;
	std::vector<uint32_t> clusters;
	Graphics::TextureBinding environment;
	Graphics::ReflectionMaps reflections{};
	Graphics::SceneInputs inputs;
	CameraAsset* fallbackSky = nullptr;
	float screenReflections = 0;

	// Selected once per visible receiver. All passes for that receiver, including decals, use the same pair.
	std::vector<ReflectionSet::Pair> probes;
	ReflectionSet::Pair activeProbes{};

	std::vector<Call> decals, transparent;
	std::vector<size_t> scattering;
	std::vector<Graphics::InstanceData> instances;
	// Copies of the opaque scene that the transparent surfaces still need.
	bool readColor = false, readDepth = false;
};
