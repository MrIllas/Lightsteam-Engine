#include "ComponentMeshRenderer.h"
#include "BakedLighting.h"
#include "RenderProfile.h"

#include "GameObject.h"
#include "ComponentTransform.h"
#include "Material.h"

#include "MeshImporter.h"

#include "ModuleResources.h"
#include "ResourceMesh.h"
#include "ResourceMaterial.h"
#include "LSUUID.h"
#include "Tools/MathGeoLibUtilities.h"

ComponentMeshRenderer::ComponentMeshRenderer(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CO_TYPE::MESH_RENDERER;
	normals = Debug_Normals::OFF;
	normalsMagnitude = 0.25f;
}

ComponentMeshRenderer::~ComponentMeshRenderer()
{
	ReleaseLods();
	if (resource != nullptr)
	{
		resource->DecreaseRC();
	}
}

void ComponentMeshRenderer::Update()
{
	if (resource && resource->meshRenderer && resource->meshRenderer->planDelete)
	{
		resource = nullptr;
	}
}

bool ComponentMeshRenderer::Bounds(float4x4& pose, AABB& box, const float4x4* supplied) const
{
	if (!active || !resource || !resource->meshRenderer || resource->meshRenderer->planDelete)
		return false;
	ComponentTransform* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!transform)
		return false;
	pose = supplied ? *supplied : transform->GetWorldMatrix();
	if (!pose.IsFinite())
		return false;
	AABB local = skin ? posedBounds : resource->meshRenderer->mesh.localAABB;
	if (!local.IsFinite())
		return false;
	box = MathGeoLibUtilities::AffineBounds(local, pose.Transposed());
	return box.IsFinite();
}

std::shared_ptr<Material> ComponentMeshRenderer::GetSharedMaterial()
{
	std::shared_ptr<Material> material = slot.GetSharedMaterial();
	if (material && !properties.values.empty())
		properties.Bind(material->GetShader());
	return material;
}

bool ComponentMeshRenderer::UsesVertexColor(const Material* source) const
{
	if (!source)
		return false;
	const float enabled = source->HasFeature(ShaderFeature::VertexColor) ? 1.f : 0.f;
	return Property(source, "vertexColor", enabled) > .5f;
}

std::shared_ptr<Material> ComponentMeshRenderer::GetMaterial()
{
	return slot.GetMaterial();
}

void ComponentMeshRenderer::SetMaterial(std::shared_ptr<Material> next)
{
	slot.SetMaterial(std::move(next));
}

void ComponentMeshRenderer::AssignMaterial(const std::string& id)
{
	slot.AssignMaterial(id);
}

void ComponentMeshRenderer::CopyMaterial(ComponentMeshRenderer& source)
{
	slot.CopyMaterial(source.slot);
}

void ComponentMeshRenderer::AssignMesh(const std::string& id)
{
	ResourceProperties* pool = ResourceProperties::Instance();
	ResourceMesh* next = pool->Find<ResourceMesh>(id.c_str());
	if (!next && !id.empty())
	{
		if (!resource)
			missingMesh = id;
		return;
	}
	if (next)
		pool->LoadResource(id);
	missingModel.clear();
	missingMesh.clear();
	if (resource)
		resource->DecreaseRC();
	resource = next;
	skin.reset();
	heldSkins.clear();
}

void ComponentMeshRenderer::SetResourceMesh(ResourceMesh* resource)
{
	this->resource = resource;
}

#pragma region Save/Load
nlohmann::ordered_json ComponentMeshRenderer::SaveUnique(nlohmann::JsonData data)
{
	if (resource != nullptr)
	{
		data.SetString("Mesh Uuid", resource->meshRenderer->uuid);
		data.SetString("Model Uuid", resource->meshRenderer->modelUuid);
	}
	else if (!missingMesh.empty())
	{
		data.SetString("Mesh Uuid", missingMesh);
		data.SetString("Model Uuid", missingModel);
	}

	if (!MaterialId().empty())
		data.SetString("Material Uuid", MaterialId());
	if (skinIndex >= 0)
		data.SetInt("Skin", skinIndex);
	if (!lods.empty())
		data.data["lods"] = Lods();
	data.SetInt("sortingLayer", sortingLayer);
	data.SetInt("sortingOrder", sortingOrder);
	data.SetInt("ink", ink);
#if LIGHTSTEAM_HAS_POLYX
	polyx.Save(data.data);
#endif
	data.SetBool("castShadows", castShadows);
	data.SetBool("receiveShadows", receiveShadows);
	if (lightmap)
		data.data["Lightmap"] = lightmap->Save();
	if (!properties.values.empty())
		GetSharedMaterial();
	if (!properties.semantics.empty())
		data.data["MaterialOverrideSemantics"] = properties.semantics;
	for (const std::pair<const std::string, ShaderValue>& keyEntry : properties.values)
	{
		const std::string& key = keyEntry.first;
		const ShaderValue& value = keyEntry.second;
		data.data["MaterialOverrides"][key] = ShaderValues::Write(value);
	}
	data.SetInt("Normals", (int)normals);
	data.SetFloat("Normals_Magnitude", normalsMagnitude);

	return data.data;
}

void ComponentMeshRenderer::LoadUnique(nlohmann::JsonData data)
{
	SetRenderOptions(data.data);
	lightmap.reset();
	if (data.data.contains("Lightmap"))
		lightmap = std::make_unique<BakedSurface>(data.data.at("Lightmap"));
	properties.Load(data.data.value("MaterialOverrides", nlohmann::ordered_json::object()),
		data.data.value("MaterialOverrideSemantics", nlohmann::ordered_json::object()));
	skinIndex = data.data.value("Skin", -1);
	std::string meshToLoad(data.GetString("Mesh Uuid"));
	std::string modelToLoad(data.GetString("Model Uuid"));

	ResourceMesh* candidate = ResourceProperties::Instance()->Find<ResourceMesh>(meshToLoad.c_str());
	if (candidate && (modelToLoad.empty() || candidate->modelUuid == modelToLoad))
	{
		AssignMesh(meshToLoad);
	}
	else if (!resource)
	{
		missingMesh = meshToLoad;
		missingModel = modelToLoad;
	}

	SetLods(data.data.value("lods", nlohmann::ordered_json::array()));
	AssignMaterial(data.data.value("Material Uuid", ""));
	SetNormals(static_cast<Debug_Normals>(data.GetInt("Normals")), data.GetFloat("Normals_Magnitude"));
}

#pragma endregion Save& Load

void ComponentMeshRenderer::SetRenderOptions(const nlohmann::ordered_json& data)
{
	for (const char* key : {"sortingLayer", "sortingOrder"})
	{
		if (!data.contains(key))
			continue;
		const nlohmann::ordered_json& value = data.at(key);
		if (!value.is_number_integer() || value < -32768 || value > 32767)
			throw std::runtime_error("Renderer sorting values must be integers between -32768 and 32767");
	}
	if (data.contains("ink") && (!data.at("ink").is_number_integer() || data.at("ink") < 0 || data.at("ink") > 3))
		throw std::runtime_error("Renderer ink must be Camera, Off, Black or White");
#if LIGHTSTEAM_HAS_POLYX
	polyx.Load(data);
#endif
	sortingLayer = data.value("sortingLayer", 0);
	sortingOrder = data.value("sortingOrder", 0);
	ink = data.value("ink", 0);
	castShadows = data.value("castShadows", true);
	receiveShadows = data.value("receiveShadows", true);
}

nlohmann::ordered_json ComponentMeshRenderer::Lods() const
{
	nlohmann::ordered_json result = nlohmann::ordered_json::array();
	for (const ComponentMeshRenderer::Lod& level : lods)
		result.push_back({{"pixels", level.pixels}, {"mesh", level.mesh}});
	return result;
}

void ComponentMeshRenderer::ReleaseLods()
{
	for (const ComponentMeshRenderer::Lod& level : lods)
	{
		if (!level.serial)
			continue;
		ResourceMesh* mesh = ResourceProperties::Instance()->Find<ResourceMesh>(level.mesh.c_str());
		if (mesh && mesh->serial == level.serial && mesh->GetRC())
			mesh->DecreaseRC();
	}
	lods.clear();
}

void ComponentMeshRenderer::SetLods(const nlohmann::ordered_json& levels)
{
	if (!levels.is_array() || (!levels.empty() && skinIndex >= 0))
		throw std::runtime_error("Mesh LODs require an array on a static mesh.");
	if (levels == Lods())
		return;
	std::vector<Lod> next;
	for (const nlohmann::ordered_json& entry : levels)
	{
		float pixels = entry.at("pixels").get<float>();
		std::string mesh = entry.at("mesh").get<std::string>();
		if (mesh.empty() || !std::isfinite(pixels) || pixels <= 0 || (!next.empty() && pixels >= next.back().pixels))
			throw std::runtime_error("Assign meshes with positive LOD pixel heights in decreasing order.");
		next.push_back({pixels, std::move(mesh)});
	}
	// Retain the alternatives once at assignment. Camera selection never performs I/O or uploads.
	ResourceProperties* pool = ResourceProperties::Instance();
	for (ComponentMeshRenderer::Lod& level : next)
	{
		ResourceMesh* mesh = pool->Find<ResourceMesh>(level.mesh.c_str());
		if (!mesh)
			continue;
		try
		{
			if (!mesh->meshRenderer)
			{
				Meshe data = MeshImporter::LoadMesh(mesh->GetProjectFile());
				uint64_t bytes = data.vertices.size() * sizeof(Graphics::VertexData) + data.indices.size() * sizeof(uint32_t);
				if (bytes > Graphics::AvailableDeviceBytes())
				{
					LOG(LOG_TYPE::ATTENTION, "Insufficient device memory for LOD mesh %s", level.mesh.c_str());
					continue;
				}
				mesh->meshRenderer = new MeshRenderer(std::move(data));
				mesh->meshRenderer->uuid = level.mesh;
				mesh->meshRenderer->modelUuid = mesh->modelUuid;
			}
			mesh->IncreaseRC();
			level.serial = mesh->serial;
		}
		catch (const std::exception& e)
		{
			LOG(LOG_TYPE::ATTENTION, "Cannot load LOD mesh %s: %s", level.mesh.c_str(), e.what());
		}
	}
	ReleaseLods();
	lods = std::move(next);
}

MeshRenderer* ComponentMeshRenderer::SelectLod(float pixels, size_t& level) const
{
	if (!HasLods())
		return nullptr;
	const size_t previous = level;
	level = 0;
	for (const ComponentMeshRenderer::Lod& entry : lods)
	{
		float threshold = entry.pixels;
		if (previous != SIZE_MAX)
			threshold *= previous > level ? 1.1f : .9f;
		if (pixels > threshold)
			break;
		++level;
	}
	// A missing or retired coarse mesh falls back to the next finer one.
	for (size_t i = level; i > 0; --i)
	{
		const ComponentMeshRenderer::Lod& entry = lods[i - 1];
		if (!entry.serial)
			continue;
		ResourceMesh* mesh = ResourceProperties::Instance()->Find<ResourceMesh>(entry.mesh.c_str());
		if (mesh && mesh->serial == entry.serial && mesh->meshRenderer && !mesh->meshRenderer->planDelete)
			return mesh->meshRenderer;
	}
	return nullptr;
}

void ComponentMeshRenderer::SetNormals(Debug_Normals mode, float magnitude)
{
	normals = mode;
	normalsMagnitude = magnitude;
}

MaterialSlot& ComponentMeshRenderer::Slot()
{
	return slot;
}

const std::string& ComponentMeshRenderer::MaterialId() const
{
	return slot.MaterialId();
}

Debug_Normals ComponentMeshRenderer::Normals() const
{
	return normals;
}

ResourceMesh* ComponentMeshRenderer::Resource() const
{
	return resource;
}

bool ComponentMeshRenderer::HasLods() const
{
	return skinIndex < 0 && !lods.empty();
}
