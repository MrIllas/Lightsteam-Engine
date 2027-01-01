#pragma once

#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float4x4.h"
#include "MathGeoLib/include/Geometry/AABB.h"

#include <vector>
#include <functional>
#include <set>
#include <string>
#include "Camera.h"
#include "Graphics.h"
#include "RenderTarget.h"
#include "ShadowAtlas.h"

struct SkinInstance;
class ComponentMeshRenderer;
class MeshRenderer;

struct RenderItem
{
	ComponentMeshRenderer* component;
	float4x4 pose;
	AABB bounds;
	SkinInstance* visualPose = nullptr;
	MeshRenderer* lod = nullptr;
	bool revealBlocker = false;
	float boundsPadding = 0;
	void IncludeDisplacement();
	AABB PaddedBounds(AABB local) const;
	bool Mirrored(const Camera& camera) const;
	Graphics::Handle Geometry() const;
	Graphics::Handle Edges() const;
};

// The visible content of a scene. Every camera that draws this frame shares it.
struct RenderScene
{
	std::vector<RenderItem> items;
	std::vector<Graphics::LightData> lights;
	std::vector<class GameObject*> lightOwners;
	std::vector<class ComponentParticleEmitter*> emitters;
	std::vector<class ComponentReflectionProbe*> reflections;
	float3 ambient = float3::zero;
	const class LightProbeGrid* lightProbes = nullptr;
	mutable std::shared_ptr<class DynamicIrradiance> dynamicIrradiance;
	std::shared_ptr<const class SceneLighting> lighting;
	std::shared_ptr<const class PostProfile> effects;
	uint32_t sunId = 0;
	float3 sunDirection = float3::zero;
	float3 sunColor = float3::zero;
	std::vector<ShadowRequest> shadows;

	void Clear();
	bool HasLods() const;
	void SelectLods(Camera& camera, const CameraMapping& mapping);
	// Both take an optional world matrix that replaces the object's transform.
	void AddMesh(ComponentMeshRenderer* mesh, const float4x4* pose = nullptr);
	void AddLight(const class ComponentLight& light, const float4x4* pose = nullptr);
};

class RenderOverlay
{
public:
	virtual ~RenderOverlay() = default;
	virtual void Prepare(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible) = 0;
	virtual void Draw(Camera& camera, const RenderScene& scene, const std::vector<size_t>& visible) = 0;
};

class Renderer
{
public:
	Renderer(float2 size, Camera* camera);
	~Renderer();

	static void DrawStack(std::vector<Camera*> cameras, int width, int height, const RenderScene& scene, bool depth = true);
	static void DrawSky(const Camera& camera);
	static void RenderFeeds(const std::vector<Camera*>& cameras, const RenderScene& scene, uint64_t frame = Graphics::FrameCount() + 1,
		class ModuleUI* ui = nullptr);
	static void Cull(Camera& camera, const std::vector<RenderItem>& items, std::vector<size_t>& indices);
	void Render(bool game = true, bool valid = true, const RenderScene& scene = {}, class ModuleUI* ui = nullptr);
	RenderOverlay* overlay = nullptr;
	bool sceneSky = true;
	bool sceneFog = true;
	bool scenePost = true;
	// Effects by name and materials by ID that only the Scene view leaves out.
	std::set<std::string> hiddenEffects;
	bool sceneLighting = true;
	unsigned cleanTarget = 0;
	Camera* cleanCamera = nullptr;
	float2 cleanSize = {0, 0};
	std::vector<size_t> cleanMeshes;
	void Resize(float2 size);

	Graphics::Handle GetTexture() const;
	uint64_t GetUiTexture() const;

	static void Collect(class GameObject* root, RenderScene& scene, const std::function<bool(GameObject*)>& exclude = {});
	static Graphics::ViewData DescribeView(Camera& camera, float2 size, const RenderScene& scene);
	static Graphics::ObjectData DescribeObject(const RenderItem& item);
	static void Draw(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible, bool depth = true,
		bool includeEmitters = true);

public:
	float2 size = {0, 0};

private:
	std::vector<size_t> meshes;
	std::unique_ptr<Camera> preview;
	void DrawEditor(Camera& lens, float2 dimensions, const RenderScene& scene, const std::vector<size_t>& indices, bool clean);

private:
	Camera* owner;
	RenderTarget frameBuffer;
};
