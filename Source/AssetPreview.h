#pragma once
#include "Renderer.h"
#include <map>
#include <memory>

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
	~AssetPreview();

	bool Empty() const { return scene.items.empty(); }
	uint64_t Revision() const { return revision; }
	size_t Vertices() const { return vertices; }
	size_t Faces() const { return faces; }
	void Render(Graphics::Handle target, float2 size, const Orbit& orbit);
	Graphics::Handle Thumbnail(const std::shared_ptr<Material>& material, int resolution);

private:
	void CollectMeshes(GameObject* node);

	std::unique_ptr<GameObject> root;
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
