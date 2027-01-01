#include "AssetPreview.h"
#include "ComponentAnimator.h"
#include "ComponentMeshRenderer.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "Material.h"
#include "MeshRenderer.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "Prefabs.h"
#include "Primitives.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "SceneFormat.h"
#include "ShaderValue.h"
#include <algorithm>
#include <numeric>
#include <stdexcept>

using Json = nlohmann::ordered_json;

namespace
{
	std::string MaterialMesh()
	{
		ProjectFolder* packages = FileSystemProperties::Instance()->packagesFolder;
		ProjectItem* file = packages ? packages->GetFile(Primitives::materialPreview) : nullptr;
		ResourceModel* model = file ? ResourceProperties::Instance()->Find<ResourceModel>(file->resUuid.c_str()) : nullptr;
		if (!model || model->meshes.empty() || !model->meshes.front())
		{
			throw std::runtime_error("Missing mesh in Packages/MaterialPreview.fbx");
		}
		return model->meshes.front()->GetUUID();
	}
}

AssetPreview::AssetPreview(Json rows)
{
	Build(std::move(rows));
	Prepare();
}

AssetPreview::AssetPreview() : root(std::make_unique<GameObject>("Preview"))
{
	Prepare();
}

AssetPreview::AssetPreview(Resource& source)
{
	const std::string id = source.GetUUID();
	if (source.GetType() == RESOURCE_TYPE::MODEL || source.GetType() == RESOURCE_TYPE::PREFAB)
	{
		Build(source.GetType() == RESOURCE_TYPE::PREFAB ? Prefabs::Resolve(id)
														: Json::parse(GameFiles::Load(source.GetProjectFile())).at("Model").get<Json>());
	}
	else
	{
		root = std::make_unique<GameObject>("Preview");
		ComponentMeshRenderer* renderer = static_cast<ComponentMeshRenderer*>(root->CreateComponent(MESH_RENDERER));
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
	Prepare();
}

// A preview supplying its own rig must not load it again during instantiation.
void AssetPreview::DetachAnimators(Json& rows)
{
	for (Json& row : rows)
	{
		for (Json& component : row.at("Components"))
		{
			if (component.at("Type") == ANIMATOR)
				component.at("Animator")["model"] = "";
		}
	}
}

void AssetPreview::Build(Json rows)
{
	for (Json& row : rows)
	{
		Json::array_t& list = row.at("Components").get_ref<Json::array_t&>();
		std::erase_if(list, [](const Json& component)
		{
			const Json& type = component.at("Type");
			return type != TRANSFORM && type != MESH_RENDERER && type != ANIMATOR;
		});
	}
	root = SceneFormat::Instantiate(rows, false);
}

void AssetPreview::Prepare()
{
	camera.frustum.positiveZ = true;
	if (!root)
		throw std::runtime_error("No preview geometry");
	CollectComponents(root.get());
	Refresh();
	if (!Empty())
	{
		AABB bounds = scene.items.front().bounds;
		for (const RenderItem& item : scene.items)
			bounds.Enclose(item.bounds);
		center = bounds.CenterPoint();
		radius = (std::max)(.001f, bounds.HalfSize().Length());
		if (materialRenderer)
		{
			// A longer lens keeps the plinth and the inclined face in frame.
			camera.frustum.verticalFov = DegToRad(34.f);
			center.y -= radius * .06f;
		}
	}
	revision = Resource::Changes();
}

const std::vector<ComponentAnimator*>& AssetPreview::Animators() const
{
	return animators;
}

void AssetPreview::Refresh()
{
	Renderer::Collect(root.get(), scene);
	visible.resize(scene.items.size());
	std::iota(visible.begin(), visible.end(), 0);
	scene.ambient = {.32f, .32f, .34f};
	scene.lights.push_back({{0, 0, 0, 0}, {-.4f, -.8f, -.45f, 0}, {.95f, .91f, .86f, 0}, {}});
	scene.lights.push_back({{0, 0, 0, 0}, {.7f, -.1f, .7f, 0}, {.47f, .54f, .65f, 0}, {}});
}

void AssetPreview::CollectComponents(GameObject* node)
{
	ComponentAnimator* animator = node->GetComponent<ComponentAnimator>(ANIMATOR);
	if (animator && animator->active)
		animators.push_back(animator);
	ComponentMeshRenderer* renderer = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
	if (renderer && renderer->Resource())
	{
		ResourceMesh* resource = renderer->Resource();
		meshes.emplace(renderer, std::pair{resource->GetUUID(), resource->serial});
		if (resource->meshRenderer)
		{
			vertices += resource->meshRenderer->mesh.vertices.size();
			faces += resource->meshRenderer->mesh.numFaces;
		}
	}
	for (GameObject* child : node->children)
		CollectComponents(child);
}

AssetPreview::~AssetPreview()
{
	// A delete or reimport can retire a cached submesh before the next UI frame.
	for (const std::pair<ComponentMeshRenderer* const, std::pair<std::string, uint64_t>>& mesh : meshes)
	{
		const ResourceMesh* current = ResourceProperties::Instance()->Find<ResourceMesh>(mesh.second.first.c_str());
		if (!current || current->serial != mesh.second.second)
			mesh.first->SetResourceMesh(nullptr);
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
	Render(target, size, camera);
}

void AssetPreview::Render(Graphics::Handle target, float2 size, Camera& view, const std::function<void()>& overlay)
{
	const float4 background = ShaderValues::ToLinear(view.options.background);
	Graphics::BeginTarget(target);
	try
	{
		Graphics::Viewport(0, 0, int(size.x), int(size.y), background.ptr(), true);
		Renderer::Draw(view, size, scene, visible);
		if (overlay)
		{
			Graphics::Viewport(0, 0, int(size.x), int(size.y), nullptr, false);
			Graphics::SetView(Renderer::DescribeView(view, size, scene));
			overlay();
		}
	}
	catch (...)
	{
		Graphics::EndTarget();
		throw;
	}
	Graphics::EndTarget();
}

std::vector<size_t> AssetPreview::Drawn(const std::string& mesh) const
{
	if (mesh.empty())
		return visible;
	for (size_t i = 0; i < scene.items.size(); ++i)
	{
		if (scene.items[i].component->Resource()->GetUUID() == mesh)
			return {i};
	}
	return {};
}

PreviewFraming AssetPreview::Measure(const std::string& mesh) const
{
	// The bounds of a skinned mesh are only an estimate, so measure its posed vertices.
	AABB bounds;
	bounds.SetNegativeInfinity();
	for (size_t index : Drawn(mesh))
	{
		const RenderItem& item = scene.items[index];
		const Meshe* geometry = item.component->VisualMesh();
		if (!geometry)
			continue;
		const float4x4 world = item.pose.Transposed();
		for (const Vertex& vertex : geometry->vertices)
			bounds.Enclose(world.TransformPos(vertex.position));
	}
	if (!bounds.IsFinite())
		throw std::runtime_error("No visible mesh");
	return PreviewFraming::Of(bounds);
}

void AssetPreview::RenderTile(Graphics::Handle target, int size, const PreviewFraming& framing, const std::string& mesh)
{
	constexpr float yaw = PreviewFraming::yaw, pitch = PreviewFraming::pitch;
	const float3 right(cosf(yaw), 0, sinf(yaw));
	const float3 up(sinf(yaw) * sinf(pitch), cosf(pitch), -cosf(yaw) * sinf(pitch));
	const float3 back(-sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch));

	Camera view;
	view.frustum.positiveZ = true;
	view.frustum.type = OrthographicFrustum;
	view.frustum.orthographicWidth = view.frustum.orthographicHeight = framing.span / PreviewFraming::fill;
	view.frustum.nearPlaneDistance = framing.span * .01f;
	view.frustum.farPlaneDistance = framing.span * 6;
	view.Move(framing.center + back * (framing.span * 3));
	view.LookAt(framing.center);

	// The lights turn with the camera. Physically based shaders divide diffuse light by pi.
	std::vector<size_t> physical, plain;
	for (size_t index : Drawn(mesh))
	{
		const std::shared_ptr<Material> material = scene.items[index].component->GetSharedMaterial();
		if (material && material->FindSemantic("metallic"))
			physical.push_back(index);
		else
			plain.push_back(index);
	}
	const float3 key = right * -.4f + up * -.8f + back * -.45f;
	const float3 rim = right * .7f + up * -.1f + back * .7f;
	const float2 extent{float(size), float(size)};
	auto draw = [&](const std::vector<size_t>& items, float power)
	{
		if (items.empty())
			return;
		scene.lights.clear();
		scene.lights.push_back({{}, {key.x, key.y, key.z, 0}, {.95f * power, .91f * power, .86f * power, 0}, {}});
		scene.lights.push_back({{}, {rim.x, rim.y, rim.z, 0}, {.47f * power, .54f * power, .65f * power, 0}, {}});
		Renderer::Draw(view, extent, scene, items);
	};

	const float clear[4]{};
	Graphics::BeginTarget(target);
	try
	{
		Graphics::Viewport(0, 0, size, size, clear, true);
		Graphics::SetWriteCoverage(true);
		draw(plain, 1);
		draw(physical, pi);
	}
	catch (...)
	{
		Graphics::SetWriteCoverage(false);
		Graphics::EndTarget();
		throw;
	}
	Graphics::SetWriteCoverage(false);
	Graphics::EndTarget();
}

Graphics::Handle AssetPreview::Thumbnail(const std::shared_ptr<Material>& material, int resolution)
{
	if (!materialRenderer || Empty() || !Graphics::Recording() || !material)
		return 0;

	// Render once into an immutable image. Frame slots can then share the cached result.
	const Graphics::Handle image = Graphics::CreateTarget(resolution, resolution);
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

bool AssetPreview::Empty() const
{
	return scene.items.empty();
}

uint64_t AssetPreview::Revision() const
{
	return revision;
}

size_t AssetPreview::Vertices() const
{
	return vertices;
}

size_t AssetPreview::Faces() const
{
	return faces;
}

GameObject* AssetPreview::Root() const
{
	return root.get();
}
