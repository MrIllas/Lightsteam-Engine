#include "ComponentMeshRenderer.h"

#include "GameObject.h"
#include "ComponentTransform.h"
#include "Material.h"

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_sdl3.h"

#include "MeshImporter.h"

#include "ModuleResources.h"
#include "ResourceModel.h"
#include "ResourceMesh.h"
#include "ResourceMaterial.h"
#include "LSUUID.h"
#include "Tools/MathGeoLibUtilities.h"

ComponentMeshRenderer::ComponentMeshRenderer(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CO_TYPE::MESH_RENDERER;


	normals = Debug_Normals::OFF;
	SetNormalsString();
	normalsMagnitude = 0.25f;
}

ComponentMeshRenderer::~ComponentMeshRenderer()
{
	ReleaseLods();
	if (resource != nullptr)
	{
		/*if (!mesh->uuid.empty() && !mesh->modelUuid.empty())
		{*/
		// ResourceModel* resource = nullptr;

		// Needs to check if contains the resource since Resources are created after imporing the Model to the project.
		/*if(ResourceProperties::Instance()->resources.count(mesh->modelUuid))
			resource = (ResourceModel*) ResourceProperties::Instance()->resources[mesh->modelUuid];*/

		// if(resource != nullptr) resource->meshRendererMap->at(mesh->uuid)->DecreaseRC();
		//}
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
	if (!active || !resource || !resource->meshRenderer || resource->meshRenderer->planDelete) return false;
	auto* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!transform) return false;
	pose = supplied ? *supplied : transform->GetWorldMatrix();
	if (!pose.IsFinite()) return false;
	auto local = skin ? posedBounds : resource->meshRenderer->mesh.localAABB;
	if (!local.IsFinite()) return false;
	box = MathGeoLibUtilities::AffineBounds(local, pose.Transposed());
	return box.IsFinite();
}

void ComponentMeshRenderer::UpdateGUI()
{
	ImGui::NewLine();

	if (ImGui::BeginCombo("Normals", normalsString.c_str()))
	{
		if (ImGui::Selectable("NONE")) normals = Debug_Normals::OFF;
		if (ImGui::Selectable("VERTEX")) normals = Debug_Normals::VERTEX;
		if (ImGui::Selectable("FACE")) normals = Debug_Normals::FACE;
		if (ImGui::Selectable("BOTH")) normals = Debug_Normals::BOTH;
		SetNormalsString();

		ImGui::EndCombo();
	}

	ImGui::NewLine();

	MeshDrop();

	if (resource == nullptr)
	{
		if (missingMesh.empty()) ImGui::Text("No mesh loaded!");
		else
		{
			ImGui::TextWrapped("Missing Mesh: %s", missingMesh.c_str());
			if (ImGui::SmallButton("Clear missing mesh"))
			{
				missingMesh.clear();
				missingModel.clear();
			}
		}
	}
	else
	{
		// Vertex
		std::string txt = "Vertices: ";
		txt += std::to_string(resource->meshRenderer->mesh.vertices.size());
		ImGui::Text(txt.c_str());

		// Indices
		txt = "Indices: ";
		txt += std::to_string(resource->meshRenderer->mesh.indices.size());
		ImGui::Text(txt.c_str());

		// Faces
		txt = "Faces: ";
		txt += std::to_string(resource->meshRenderer->mesh.numFaces);
		ImGui::Text(txt.c_str());
	}
}

void ComponentMeshRenderer::MeshDrop()
{
	std::string buttonValue = "Drop mesh";
	ImGui::Button(buttonValue.c_str(), {100, 100});

	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("MeshCFF"))
		{
			const auto* id = static_cast<const char*>(payload->Data);
			auto* resources = ResourceProperties::Instance();
			if (resources->Find<ResourceMesh>(id))
			{
				AssignMesh(id);
			}
		}
		ImGui::EndDragDropTarget();
	}
}

std::shared_ptr<Material> ComponentMeshRenderer::GetSharedMaterial()
{
	if (runtimeMaterial || materialLookup == Resource::Changes()) return material;
	auto* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(materialId.c_str());
	material = asset ? asset->Get() : nullptr;
	materialLookup = Resource::Changes();
	return material;
}

std::shared_ptr<Material> ComponentMeshRenderer::GetMaterial()
{
	if (ownsMaterial) return material;
	auto shared = GetSharedMaterial();
	if (!shared) return nullptr;
	auto copy = std::make_shared<Material>(*shared);
	copy->uuid = LS_UUID::Generate();
	copy->name += " (Instance)";
	SetMaterial(copy);
	ownsMaterial = true;
	return copy;
}

void ComponentMeshRenderer::SetMaterial(std::shared_ptr<Material> next)
{
	materialId = next ? next->uuid : "";
	material = std::move(next);
	runtimeMaterial = material != nullptr;
	ownsMaterial = false;
}

void ComponentMeshRenderer::AssignMaterial(const std::string& id)
{
	material.reset();
	materialId = id;
	materialLookup = 0;
	runtimeMaterial = ownsMaterial = false;
}

void ComponentMeshRenderer::CopyMaterial(ComponentMeshRenderer& source)
{
	if (!source.runtimeMaterial)
	{
		AssignMaterial(source.materialId);
		return;
	}
	SetMaterial(source.material);
	if (!source.ownsMaterial) return;
	auto copy = std::make_shared<Material>(*source.material);
	copy->uuid = LS_UUID::Generate();
	SetMaterial(copy);
	ownsMaterial = true;
}

void ComponentMeshRenderer::AssignMesh(const std::string& id)
{
	auto* pool = ResourceProperties::Instance();
	auto* next = pool->Find<ResourceMesh>(id.c_str());
	if (!next && !id.empty())
	{
		if (!resource) missingMesh = id;
		return;
	}
	if (next) pool->LoadResource(id);
	missingModel.clear();
	missingMesh.clear();
	if (resource) resource->DecreaseRC();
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

	if (!materialId.empty()) data.SetString("Material Uuid", materialId);
	if (skinIndex >= 0) data.SetInt("Skin", skinIndex);
	if (!lods.empty()) data.data["lods"] = Lods();
	data.SetInt("profile", int(profile));
	data.SetInt("sortingLayer", sortingLayer);
	data.SetInt("sortingOrder", sortingOrder);
	data.SetInt("ink", ink);
	data.SetInt("polyxSnap", int(polyx.snap));
	data.SetInt("polyxReveal", int(polyx.reveal));
	data.SetFloat("polyxYaw", polyx.yaw);
	data.SetBool("polyxStatic", polyx.isStatic);
	data.SetBool("castShadows", castShadows);
	data.SetBool("receiveShadows", receiveShadows);
	for (const auto& [key, value] : properties.values)
	{
		data.data["MaterialOverrides"][key] = ShaderValues::Write(value);
	}
	data.SetInt("Normals", (int)normals);
	data.SetFloat("Normals_Magnitude", normalsMagnitude);

	return data.data;
}

void ComponentMeshRenderer::LoadUnique(nlohmann::JsonData data)
{
	SetRenderOptions(data.data);
	properties.Load(data.data.value("MaterialOverrides", nlohmann::ordered_json::object()));
	skinIndex = data.data.value("Skin", -1);
	std::string meshToLoad(data.GetString("Mesh Uuid"));
	std::string modelToLoad(data.GetString("Model Uuid"));

	auto* candidate = ResourceProperties::Instance()->Find<ResourceMesh>(meshToLoad.c_str());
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
	const auto style = data.value("profile", RenderProfile::Inherit);
	for (const char* key : {"sortingLayer", "sortingOrder"})
	{
		if (!data.contains(key)) continue;
		const auto& value = data.at(key);
		if (!value.is_number_integer() || value < -32768 || value > 32767)
			throw std::runtime_error("Renderer sorting values must be integers between -32768 and 32767");
	}
	if (data.contains("ink") && (!data.at("ink").is_number_integer() || data.at("ink") < 0 || data.at("ink") > 3))
		throw std::runtime_error("Renderer ink must be Camera, Off, Black or White");
	auto snap = data.value("polyxSnap", 0);
	auto reveal = data.value("polyxReveal", 0);
	if (reveal < 0 || reveal > 2) throw std::runtime_error("Invalid Polyx reveal role");
	auto yaw = data.value("polyxYaw", 0.f);
	bool fixed = data.value("polyxStatic", true);
	if (snap < 0 || snap > int(PolyxMeshSettings::Snap::Off) || !std::isfinite(yaw) || yaw < 0 || yaw > 360)
		throw std::runtime_error("Invalid Polyx snap settings");
	profile = style;
	sortingLayer = data.value("sortingLayer", 0);
	sortingOrder = data.value("sortingOrder", 0);
	ink = data.value("ink", 0);
	polyx = {PolyxMeshSettings::Snap(snap), PolyxMeshSettings::Reveal(reveal), yaw, fixed};
	castShadows = data.value("castShadows", true);
	receiveShadows = data.value("receiveShadows", true);
}

nlohmann::ordered_json ComponentMeshRenderer::Lods() const
{
	auto result = nlohmann::ordered_json::array();
	for (const auto& level : lods)
		result.push_back({{"pixels", level.pixels}, {"mesh", level.mesh}});
	return result;
}

void ComponentMeshRenderer::ReleaseLods()
{
	for (const auto& level : lods)
	{
		if (!level.serial) continue;
		auto* mesh = ResourceProperties::Instance()->Find<ResourceMesh>(level.mesh.c_str());
		if (mesh && mesh->serial == level.serial && mesh->GetRC()) mesh->DecreaseRC();
	}
	lods.clear();
}

void ComponentMeshRenderer::SetLods(const nlohmann::ordered_json& levels)
{
	if (!levels.is_array() || (!levels.empty() && skinIndex >= 0))
		throw std::runtime_error("Mesh LODs require an array on a static mesh.");
	if (levels == Lods()) return;
	std::vector<Lod> next;
	for (const auto& entry : levels)
	{
		float pixels = entry.at("pixels").get<float>();
		auto mesh = entry.at("mesh").get<std::string>();
		if (mesh.empty() || !std::isfinite(pixels) || pixels <= 0 || (!next.empty() && pixels >= next.back().pixels))
			throw std::runtime_error("Assign meshes with positive LOD pixel heights in decreasing order.");
		next.push_back({pixels, std::move(mesh)});
	}
	// Retain the alternatives once at assignment. Camera selection never performs I/O or uploads.
	auto* pool = ResourceProperties::Instance();
	for (auto& level : next)
	{
		auto* mesh = pool->Find<ResourceMesh>(level.mesh.c_str());
		if (!mesh) continue;
		try
		{
			if (!mesh->meshRenderer)
			{
				auto data = MeshImporter::LoadMesh(mesh->GetProjectFile());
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
	if (!HasLods()) return nullptr;
	const auto previous = level;
	level = 0;
	for (const auto& entry : lods)
	{
		float threshold = entry.pixels;
		if (previous != SIZE_MAX) threshold *= previous > level ? 1.1f : .9f;
		if (pixels > threshold) break;
		++level;
	}
	// A missing or retired coarse mesh falls back to the next finer one.
	for (size_t i = level; i > 0; --i)
	{
		const auto& entry = lods[i - 1];
		if (!entry.serial) continue;
		auto* mesh = ResourceProperties::Instance()->Find<ResourceMesh>(entry.mesh.c_str());
		if (mesh && mesh->serial == entry.serial && mesh->meshRenderer && !mesh->meshRenderer->planDelete)
			return mesh->meshRenderer;
	}
	return nullptr;
}

void ComponentMeshRenderer::SetNormals(Debug_Normals mode, float magnitude)
{
	normals = mode;
	normalsMagnitude = magnitude;
	SetNormalsString();
}

void ComponentMeshRenderer::SetNormalsString()
{
	switch (normals)
	{
		case Debug_Normals::OFF: normalsString = "NONE"; break;
		case Debug_Normals::VERTEX: normalsString = "VERTEX"; break;
		case Debug_Normals::FACE: normalsString = "FACE"; break;
		case Debug_Normals::BOTH: normalsString = "BOTH"; break;
	}
}
