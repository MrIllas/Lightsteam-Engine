#pragma once
#include "PreviewFraming.h"
#include "Renderer.h"
#include "Nlohmann/json.hpp"
#include <functional>
#include <map>
#include <memory>

class ComponentAnimator;
class GameObject;
class Resource;
class Material;

// Editor-only geometry and lights, independent of the active scene and its cameras.
class AssetPreview
{
public:
	struct Orbit
	{
		float yaw = .45f, pitch = .3f, zoom = 1;
	};

	explicit AssetPreview(Resource& source);
	// Builds objects that are already loaded, such as those of a model file.
	explicit AssetPreview(nlohmann::ordered_json rows);
	// An empty world, for skeletons without a mesh.
	AssetPreview();
	~AssetPreview();

	bool Empty() const { return scene.items.empty(); }
	uint64_t Revision() const { return revision; }
	size_t Vertices() const { return vertices; }
	size_t Faces() const { return faces; }
	void Render(Graphics::Handle target, float2 size, const Orbit& orbit);
	// Draws from any camera. The overlay adds its shapes to the picture.
	void Render(Graphics::Handle target, float2 size, Camera& view, const std::function<void()>& overlay = {});
	Graphics::Handle Thumbnail(const std::shared_ptr<Material>& material, int resolution);

	GameObject* Root() const { return root.get(); }
	static void DetachAnimators(nlohmann::ordered_json& rows);
	const std::vector<ComponentAnimator*>& Animators() const { return animators; }
	// Reads the objects again after a new pose.
	void Refresh();
	// A mesh ID limits both to the first object that draws this mesh.
	PreviewFraming Measure(const std::string& mesh = {}) const;
	// Draws from the Vault's angle over a clear background.
	void RenderTile(Graphics::Handle target, int size, const PreviewFraming& framing, const std::string& mesh = {});

private:
	void Build(nlohmann::ordered_json rows);
	void Prepare();
	void CollectComponents(GameObject* node);
	std::vector<size_t> Drawn(const std::string& mesh) const;

	std::unique_ptr<GameObject> root;
	std::vector<ComponentAnimator*> animators;
	std::map<ComponentMeshRenderer*, std::pair<std::string, uint64_t>> meshes;
	ComponentMeshRenderer* materialRenderer = nullptr;
	Camera camera;
	RenderScene scene;
	std::vector<size_t> visible;
	float3 center;
	float radius = 1;
	size_t vertices = 0, faces = 0;
	uint64_t revision = 0;
};
