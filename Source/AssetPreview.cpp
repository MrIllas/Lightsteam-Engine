#include "AssetPreview.h"
#include "ComponentMeshRenderer.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "MeshRenderer.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "Prefabs.h"
#include "Primitives.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "SceneFormat.h"
#include <algorithm>
#include <numeric>
#include <stdexcept>

namespace
{
	std::string MaterialMesh()
	{
		auto* packages = FileSystemProperties::Instance()->packagesFolder;
		auto* file = packages ? packages->GetFile(Primitives::materialPreview) : nullptr;
		auto* model = file ? ResourceProperties::Instance()->Find<ResourceModel>(file->resUuid.c_str()) : nullptr;
		if (!model || model->meshes.empty() || !model->meshes.front())
		{
			throw std::runtime_error("Missing mesh in Packages/MaterialPreview.fbx");
		}
		return model->meshes.front()->GetUUID();
	}
}

AssetPreview::AssetPreview(Resource& source)
{
	camera.frustum.positiveZ = true;
	const auto id = source.GetUUID();
	if (source.GetType() == RESOURCE_TYPE::MODEL || source.GetType() == RESOURCE_TYPE::PREFAB)
	{
		using Json = nlohmann::ordered_json;
		auto rows = source.GetType() == RESOURCE_TYPE::PREFAB
			? Prefabs::Resolve(id)
			: Json::parse(GameFiles::Load(source.GetProjectFile())).at("Model").get<Json>();
		for (auto& row : rows)
		{
			auto& list = row.at("Components").get_ref<Json::array_t&>();
			std::erase_if(list, [](const Json& component)
			{
				const auto& type = component.at("Type");
				return type != TRANSFORM && type != MESH_RENDERER && type != ANIMATOR;
			});
		}
		root = SceneFormat::Instantiate(rows, false);
	}
	else
	{
		root = std::make_unique<GameObject>("Preview");
		auto* renderer = static_cast<ComponentMeshRenderer*>(root->CreateComponent(MESH_RENDERER));
		if (source.GetType() == RESOURCE_TYPE::MATERIAL)
		{
			renderer->AssignMesh(MaterialMesh());
			renderer->AssignMaterial(id);
			materialRenderer = renderer;
		}
		else
		{
			renderer->AssignMesh(id);
			renderer->AssignMaterial(Primitives::DefaultMaterial());
		}
	}
	if (!root) throw std::runtime_error("No preview geometry");
	CollectMeshes(root.get());
	Renderer::Collect(root.get(), scene);
	visible.resize(scene.items.size());
	std::iota(visible.begin(), visible.end(), 0);
	if (!Empty())
	{
		auto bounds = scene.items.front().bounds;
		for (const auto& item : scene.items) bounds.Enclose(item.bounds);
		center = bounds.CenterPoint();
		radius = (std::max)(.001f, bounds.HalfSize().Length());
		if (materialRenderer)
		{
			// A longer lens keeps the plinth and the inclined face in frame.
			camera.frustum.verticalFov = DegToRad(34.f);
			center.y -= radius * .06f;
		}
	}
	scene.ambient = {.32f, .32f, .34f};
	scene.lights.push_back({{0, 0, 0, 0}, {-.4f, -.8f, -.45f, 0}, {.95f, .91f, .86f, 0}, {}});
	scene.lights.push_back({{0, 0, 0, 0}, {.7f, -.1f, .7f, 0}, {.47f, .54f, .65f, 0}, {}});
	revision = Resource::Changes();
}

void AssetPreview::CollectMeshes(GameObject* node)
{
	auto* renderer = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
	if (renderer && renderer->Resource())
	{
		auto* resource = renderer->Resource();
		meshes.emplace(renderer, std::pair{resource->GetUUID(), resource->serial});
		if (resource->meshRenderer)
		{
			vertices += resource->meshRenderer->mesh.vertices.size();
			faces += resource->meshRenderer->mesh.numFaces;
		}
	}
	for (auto* child : node->children) CollectMeshes(child);
}

AssetPreview::~AssetPreview()
{
	// A delete or reimport can retire a cached submesh before the next UI frame.
	for (auto& [renderer, ref] : meshes)
	{
		auto* current = ResourceProperties::Instance()->Find<ResourceMesh>(ref.first.c_str());
		if (!current || current->serial != ref.second) renderer->SetResourceMesh(nullptr);
	}
}

void AssetPreview::Render(Graphics::Handle target, float2 size, const Orbit& orbit)
{
	camera.SetAspectRatio(size.x / size.y);
	camera.frustum.nearPlaneDistance = radius * .005f;
	camera.frustum.farPlaneDistance = radius * 20;
	const float3 offset(-sinf(orbit.yaw) * cosf(orbit.pitch), sinf(orbit.pitch), cosf(orbit.yaw) * cosf(orbit.pitch));
	const float distance = radius * (materialRenderer ? 2.7f : 1.95f);
	camera.Move(center + offset * (distance / orbit.zoom));
	camera.LookAt(center);
	Graphics::BeginTarget(target);
	try
	{
		Renderer::Draw(camera, size, scene, visible);
	}
	catch (...)
	{
		Graphics::EndTarget();
		throw;
	}
	Graphics::EndTarget();
}

Graphics::Handle AssetPreview::Thumbnail(const std::shared_ptr<Material>& material, int resolution)
{
	if (!materialRenderer || Empty() || !Graphics::Recording() || !material) return 0;

	// Render once into an immutable image. Frame slots can then share the cached result.
	const auto image = Graphics::CreateTarget(resolution, resolution);
	try
	{
		materialRenderer->SetMaterial(material);
		Render(image, {float(resolution), float(resolution)}, {});
	}
	catch (...)
	{
		materialRenderer->SetMaterial(nullptr);
		Graphics::Destroy(image);
		throw;
	}
	materialRenderer->SetMaterial(nullptr);
	return image;
}
