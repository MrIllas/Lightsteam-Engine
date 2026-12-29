#include "MeshImporter.h"
#include "AnimationImport.h"
#include "Tools/AssimpUtilities.h"
#include "ComponentAnimator.h"
#include <memory>
#include <filesystem>
#include <map>

#include "assimp/cimport.h"
#include "assimp/scene.h"
#include "assimp/postprocess.h"

#pragma comment(lib, "assimp.lib")

#include "GameObject.h"

#include "ComponentTransform.h"
#include "ComponentMeshRenderer.h"

#include "ModuleScene.h"
#include "ProjectManager.h"
#include "ResourceModel.h"
#include "LSUUID.h"

#include "ModuleResources.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include "Tools/DevILUtilities.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "Material.h"
#include "Primitives.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"
#include "GameConfig.h"

#include "MathGeoLib/include/Math/MathFunc.h"

void MeshImporter::Init()
{
	// Assimp can emit diagnostics until the final import completes.
	static aiLogStream stream{[](const char* message, char*) { OutputDebugStringA(message); }, nullptr};
	aiAttachLogStream(&stream);
}

void MeshImporter::CleanUp()
{
	// detach log stream
	aiDetachAllLogStreams();
}

namespace
{
	using Json = Animation::Json;
	namespace fs = std::filesystem;

	std::string BasePath(const ResourceModel& model)
	{
		auto source = fs::path(model.GetAssetsFile());
		return (source.parent_path() / source.stem()).generic_string();
	}

	bool MatchesSampler(const Json& meta, const Animation::SurfaceMap& map)
	{
		if (meta.contains("Sampling")) return ResourceTexture::ReadSampler(meta) == map.sampling;
		// Old imports used repeat and a single point/linear switch. Do not fork the
		// texture merely to apply the new anisotropy default on a model reimport.
		if (map.sampling.wrapU != TextureWrap::Repeat || map.sampling.wrapV != TextureWrap::Repeat) return false;
		const auto previous = map.nearest ? MinFilter::PointMipPoint : MinFilter::LinearMipLinear;
		return map.sampling.minFilter == MinFilter::MatchPointFilter || map.sampling.minFilter == previous;
	}

	std::string ImportMap(ResourceModel& model, const std::string& slot, const Animation::SurfaceMap& map,
		const std::string& bytes, float cutoff)
	{
		const bool normal = slot == "normalMap" || slot == "coatNormalMap";
		const bool linear = slot != "albedo" && slot != "emissionMap" && slot != "sheenColorMap";
		std::string name = slot == "albedo" ? "Albedo" : slot;
		auto stem = BasePath(model) + "_" + name + "_" + std::to_string(map.image);
		auto* files = FileSystemProperties::Instance();
		if (!files->IsAssetPath(stem + ".png")) return {};
		auto png = DevILUtilities::BaseColorPNG(bytes);
		std::string path;
		for (unsigned suffix = 0;; ++suffix)
		{
			if (suffix >= 1024) throw std::runtime_error("Too many existing textures for " + stem);
			path = stem + (suffix ? "_" + std::to_string(suffix) : "") + ".png";
			if (!fs::exists(path) && !fs::exists(path + ".meta")) break;
			if (!fs::exists(path) || !fs::exists(path + ".meta") || GameFiles::Read(path) != png) continue;
			auto meta = Json::parse(GameFiles::Read(path + ".meta"));
			if (meta.value("NormalMap", false) == normal && meta.value("AlphaCutoff", 0.f) == cutoff &&
				meta.value("Linear", false) == linear && meta.value("Nearest", false) == map.nearest &&
				meta.value("Mipmaps", false) == map.mipmaps && MatchesSampler(meta, map)) return meta.at("UUID");
		}
		if (!files->CanUserWrite(path)) return {};
		GameFiles::Write(path, png);
		auto texture = std::make_unique<ResourceTexture>(LS_UUID::Generate());
		texture->SetAssetsFile(path);
		texture->SetName(ProjectManager::GetFilename(path));
		texture->linear = linear;
		texture->normalMap = normal;
		texture->alphaCutoff = cutoff;
		texture->nearest = map.nearest;
		texture->sampling = map.sampling;
		texture->mipmaps = map.mipmaps;
		TextureImporter::ImportToProject(texture.get());
		if (texture->GetProjectFile().empty()) throw std::runtime_error("Cannot import " + path);
		texture->Save();
		auto id = texture->GetUUID();
		ResourceProperties::Instance()->resources.emplace(id, texture.get());
		texture.release();
		return id;
	}

	std::string EmbeddedImage(const aiTexture& texture)
	{
		if (!texture.pcData || !texture.mWidth) throw std::runtime_error("Invalid embedded material texture");
		if (texture.mHeight) return DevILUtilities::BgraPNG(texture.mWidth, texture.mHeight, texture.pcData);
		if (texture.mWidth > 128u * 1024 * 1024) throw std::runtime_error("Embedded texture is too large");
		return std::string(reinterpret_cast<const char*>(texture.pcData), texture.mWidth);
	}

	bool PBRShader(const std::string& shader)
	{
		return shader == Shader::pbr || shader == Shader::layeredPbr || shader == Shader::glass;
	}

	void ApplyLayers(Material& material, const Animation::Surface& surface)
	{
		const auto& layer = *surface.layers;
		// A transmission map multiplies the factor, whose glTF default is zero.
		const bool glass = layer.transmission > 0;
		material.SetShader(glass ? Shader::glass : Shader::layeredPbr);
		if (glass)
		{
			material.Set("blendCoverage", float(surface.blend));
		}
		material.Set("coat", layer.coat);
		material.Set("coatRoughness", layer.coatRoughness);
		material.Set("coatNormalScale", layer.coatNormalScale);
		material.Set("useCoatNormal", float(surface.maps.contains("coatNormalMap")));
		material.Set("anisotropy", layer.anisotropy);
		material.Set("anisotropyRotation", layer.anisotropyRotation);
		material.Set("useAnisotropyMap", float(surface.maps.contains("anisotropyMap")));
		material.Set("sheen", layer.sheenColor.LengthSq() > 0 ? 1.f : 0.f);
		material.Set("sheenColor", ShaderValues::ToGamma(float4(layer.sheenColor, 1)));
		material.Set("sheenRoughness", layer.sheenRoughness);
		material.Set("transmission", layer.transmission);
		material.Set("ior", layer.ior);
		material.Set("thickness", layer.thickness);
		material.Set("thicknessMapGreen", float(surface.maps.contains("thicknessMap")));
		material.Set("thicknessInModelUnits", 1.f);
		material.Set("attenuationColor", ShaderValues::ToGamma(float4(layer.attenuationColor, 1)));
		material.Set("attenuationDistance", layer.attenuationDistance);
	}

	void ApplySurface(Material& material, const Animation::Surface& surface, bool usePBR)
	{
		material.Set("color", ShaderValues::ToGamma(surface.color));
		MaterialState state;
		if (surface.doubleSided) state.cull = Graphics::CullMode::Off;
		if (surface.blend)
		{
			state.blend = Graphics::BlendMode::Alpha;
			state.depthWrite = false;
		}
		material.SetOverrides(state);
		if (surface.unlit)
		{
			material.Set("vertexColor", 1.f);
		}
		else if (usePBR)
		{
			if (surface.layers) ApplyLayers(material, surface);
			else material.SetShader(Shader::pbr);
			material.Set("metallic", surface.metallic);
			material.Set("roughness", surface.roughness);
			material.Set("normalScale", surface.normalScale);
			material.Set("occlusionStrength", surface.occlusionStrength);
			material.Set("emission", ShaderValues::ToGamma(surface.emission));
		}
		else return;
		material.Set("cutoff", surface.cutoff);
		for (const auto& [slot, map] : surface.maps)
		{
			if (surface.unlit && slot != "albedo") continue;
			material.Set(slot + "UV", float(map.uv));
			const std::string prefix = slot == "albedo" ? "uv" : slot;
			material.Set(prefix + "Transform", map.transform);
			material.Set(prefix + "Rotation", map.rotation);
		}
	}

	// Update only properties still matching the previous import. An explicit deletion is an edit too.
	void MergeDefaults(Json& current, const Json& previous, const Json& incoming)
	{
		if (current.at("Shader") != previous.at("Shader")) return;
		current["Shader"] = incoming.at("Shader");
		for (const char* section : {"Properties", "State"})
		{
			auto& values = current.at(section);
			const auto& old = previous.at(section);
			const auto& next = incoming.at(section);
			for (const auto& [key, value] : old.items())
			{
				if (!values.contains(key) || values.at(key) != value) continue;
				if (next.contains(key)) values[key] = next.at(key);
				else values.erase(key);
			}
			for (const auto& [key, value] : next.items())
				if (!old.contains(key) && !values.contains(key)) values[key] = value;
		}
	}

	void BindGltfMaps(ResourceModel& resource, Material& material, const Animation::Model& model, const Animation::Surface& surface)
	{
		for (const auto& [slot, map] : surface.maps)
		{
			if (surface.unlit && slot != "albedo") continue;
			const auto id = ImportMap(resource, slot, map, model.images.at(map.image),
				slot == "albedo" ? surface.cutoff : 0.f);
			if (!id.empty()) material.Set(slot, TextureReference{id});
		}
	}

	bool RefreshSurface(ResourceModel& model, const std::string& key, Material& material, bool keepMaps,
		const Animation::Model* source = nullptr, int index = -1)
	{
		auto& imports = model.importedMaterials;
		if (!imports.contains(key)) return false;
		auto& previous = imports.at(key);
		if (!previous.is_object() || previous.value("SourceModel", "") != model.GetUUID()) return false;
		auto id = previous.value("UUID", "");
		auto* existing = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
		if (id.empty() || !existing || !existing->Editable()) return false;
		const auto& path = existing->GetAssetsFile();
		if (!fs::is_regular_file(path) || !fs::is_regular_file(path + ".meta")) return false;
		if (Json::parse(GameFiles::Read(path + ".meta")).value("UUID", "") != id) return false;
		auto current = Json::parse(GameFiles::Read(path));
		if (current.value("UUID", "") != id || current.at("Shader") != previous.at("Shader")) return false;
		if (source)
		{
			if (previous.at("Name") != material.name) return false;
			BindGltfMaps(model, material, *source, source->materials.at(index));
		}
		material.uuid = id;
		auto incoming = material.Save();
		if (keepMaps)
		{
			if (previous.at("Name") != incoming.at("Name") || previous.at("Shader") != incoming.at("Shader")) return false;
			for (const auto& [name, value] : previous.at("Properties").items())
				if (value.is_string()) incoming["Properties"][name] = value;
		}
		auto merged = current;
		MergeDefaults(merged, previous, incoming);
		if (merged != current)
		{
			Material staged;
			staged.Load(merged);
			GameFiles::Replace(path, merged.dump(4));
			existing->ImportToProject();
			if (!existing->Problem().empty())
			{
				GameFiles::Replace(path, current.dump(4));
				throw std::runtime_error(existing->Problem());
			}
			existing->Reload();
		}
		incoming["SourceModel"] = model.GetUUID();
		previous = std::move(incoming);
		return merged != current;
	}

	std::string SaveSurface(ResourceModel& model, const std::string& key, unsigned slot, Material& material)
	{
		auto* pool = ResourceProperties::Instance();
		auto* files = FileSystemProperties::Instance();
		auto& imports = model.importedMaterials;
		if (imports.contains(key))
		{
			const auto& previous = imports.at(key);
			const auto id = previous.at("UUID").get<std::string>();
			// A copied model starts with its own mapped materials. Only a later reimport updates those defaults.
			if (!model.GetProjectFile().empty()) RefreshSurface(model, key, material, false);
			return id;
		}

		const auto base = BasePath(model) + "_Material_" + std::to_string(slot);
		auto path = base + ".material";
		if (!files->IsAssetPath(path) || !files->CanUserWrite(path)) return {};
		if (fs::exists(path) || fs::exists(path + ".meta"))
		{
			path = base + "_" + LS_UUID::Generate() + ".material";
		}
		material.uuid = LS_UUID::Generate();
		auto resource = std::make_unique<ResourceMaterial>(material.uuid);
		resource->SetAssetsFile(path);
		auto incoming = material.Save();
		GameFiles::Write(path, incoming.dump(4));
		resource->ImportToProject();
		if (!resource->Problem().empty()) throw std::runtime_error(resource->Problem());
		resource->Save();
		incoming["SourceModel"] = model.GetUUID();
		imports[key] = std::move(incoming);
		pool->resources.emplace(material.uuid, resource.get());
		resource.release();
		return material.uuid;
	}

	std::string SourceKey(const Animation::Surface& surface, int index, const std::map<std::string, unsigned>& names)
	{
		if (!surface.name.empty() && names.at(surface.name) == 1) return "name:" + surface.name;
		return "slot:" + std::to_string(index);
	}

	void ImportSurfaces(ResourceModel& resource, Animation::Model& model)
	{
		std::map<std::string, unsigned> names;
		for (const auto& [index, surface] : model.materials) ++names[surface.name];
		std::map<int, std::string> ids;
		for (const auto& [index, surface] : model.materials)
		{
			const auto key = SourceKey(surface, index, names);
			if (!resource.importedMaterials.contains(key) && surface.maps.contains("albedo"))
			{
				auto image = surface.maps.at("albedo").image;
				const auto legacy = BasePath(resource) + "_Albedo_" + std::to_string(image) + ".material";
				if (fs::exists(legacy) && fs::exists(legacy + ".meta"))
				{
					ids[index] = Json::parse(GameFiles::Read(legacy + ".meta")).at("UUID");
					continue;
				}
			}
			const auto name = surface.name.empty() ? "Material " + std::to_string(index) : surface.name;
			// A change of project defaults must not change a previously imported material.
			const bool existing = resource.importedMaterials.contains(key);
			const auto initial = existing ?
				resource.importedMaterials.at(key).value("Shader", Shader::lit) : Material::InitialShader();
			Material material(name, surface.unlit ? Shader::unlit : initial);
			// An existing PBR material must receive glTF's default factors (1, 1)
			// even when the file only specifies a base color.
			ApplySurface(material, surface, PBRShader(initial) || (!existing && surface.pbr) ||
				(initial == Shader::lit && surface.layers.has_value()));
			BindGltfMaps(resource, material, model, surface);
			ids[index] = SaveSurface(resource, key, index, material);
		}
		for (auto& part : model.parts)
			if (part.sourceMaterial >= 0) part.material = ids.at(part.sourceMaterial);
	}
}

size_t MeshImporter::ReimportMaterials(ResourceModel& resource)
{
	auto* files = FileSystemProperties::Instance();
	const auto& path = resource.GetAssetsFile();
	if (resource.importedMaterials.empty() || !files->IsAssetPath(path) || !files->CanUserWrite(path)) return 0;
	if (!std::filesystem::is_regular_file(path + ".meta")) return 0;
	auto metadata = Json::parse(GameFiles::Read(path + ".meta"));
	if (metadata.value("UUID", "") != resource.GetUUID() || !metadata.contains("Imported Materials") ||
		metadata.at("Imported Materials") != resource.importedMaterials) return 0;
	auto extension = std::filesystem::path(path).extension().string();
	std::ranges::transform(extension, extension.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
	size_t updated = 0;
	auto refresh = [&](const std::string& key, int index, Animation::Surface& surface, const Animation::Model* source = nullptr)
	{
		if (!resource.importedMaterials.contains(key)) return;
		auto& previous = resource.importedMaterials.at(key);
		if (!previous.is_object() || previous.value("SourceModel", "") != resource.GetUUID()) return;
		auto shader = previous.value("Shader", "");
		if (shader != Shader::lit && shader != Shader::unlit && !PBRShader(shader)) return;
		if ((shader == Shader::unlit) != surface.unlit) return;
		const auto name = surface.name.empty() ? "Material " + std::to_string(index) : surface.name;
		Material material(name, shader);
		ApplySurface(material, surface, (PBRShader(shader) && (source || surface.pbr)) ||
			(shader == Shader::lit && surface.layers.has_value()));
		if (RefreshSurface(resource, key, material, !source, source, index)) ++updated;
	};
	const auto baseline = resource.importedMaterials;
	if (extension == ".gltf" || extension == ".glb")
	{
		auto model = Animation::ReadGltf(path);
		std::map<std::string, unsigned> names;
		for (const auto& [index, surface] : model.materials) ++names[surface.name];
		for (auto& [index, surface] : model.materials)
			refresh(SourceKey(surface, index, names), index, surface, &model);
	}
	else
	{
		auto scene = AssimpUtilities::Import(path);
		for (unsigned i = 0; i < scene->mNumMaterials; ++i)
		{
			Animation::Surface surface;
			AssimpUtilities::ReadSurface(*scene->mMaterials[i], surface);
			refresh("assimp:" + std::to_string(i), i, surface);
		}
	}
	if (resource.importedMaterials != baseline) resource.Save();
	return updated;
}

namespace
{
	void TrimMeshes(ResourceModel& model, size_t count)
	{
		auto& pool = ResourceProperties::Instance()->resources;
		while (model.meshes.size() > count)
		{
			auto* mesh = model.meshes.back();
			model.meshes.pop_back();
			// A live renderer retains its old data until the resource pool is released.
			if (mesh->GetRC()) continue;
			auto entry = pool.find(mesh->GetUUID());
			if (entry != pool.end() && entry->second == mesh)
			{
				pool.erase(entry);
				mesh->CleanInstance();
				delete mesh;
			}
		}
	}
}

void MeshImporter::ImportToProject(ResourceModel* resource)
{
	const size_t previous = resource->meshes.size();
	try
	{
		ImportModel(resource);
	}
	catch (...)
	{
		TrimMeshes(*resource, previous);
		throw;
	}
}

void MeshImporter::ImportModel(ResourceModel* resource)
{
	auto extension = std::filesystem::path(resource->GetAssetsFile()).extension().string();
	std::ranges::transform(extension, extension.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
	if (extension == ".gltf" || extension == ".glb")
	{
		auto model = Animation::ReadGltf(resource->GetAssetsFile());
		ImportSurfaces(*resource, model);
		SaveAnimated(model, resource);
		return;
	}
	std::unique_ptr<GameObject> parent;
	size_t nextMesh = 0;
	// GlobalScale converts the unit that the file declares to metres.
	auto imported = AssimpUtilities::Import(resource->GetAssetsFile());
	const aiScene* scene = imported.get();
	aiNode* node = nullptr;
	if (!scene || !scene->mRootNode) throw std::runtime_error(aiGetErrorString());
	bool animated = scene->HasAnimations();
	for (unsigned i = 0; i < scene->mNumMeshes; ++i)
	{
		auto mesh = scene->mMeshes[i];
		if (mesh->HasBones() || mesh->mNumAnimMeshes) animated = true;
	}
	if (animated)
	{
		Animation::Model model;
		model.rig = Animation::ImportRig(*scene);
		auto materials = GetMaterials(scene->mMaterials, scene->mNumMaterials, resource, scene);
		for (unsigned i = 0; i < scene->mNumMeshes; ++i)
		{
			auto mesh = scene->mMeshes[i];
			model.parts.push_back({mesh->mName.C_Str(), GenerateMesh(mesh, &model.rig.skins.at(i), scene),
				materials.at(mesh->mMaterialIndex)});
		}
		SaveAnimated(model, resource);
		return;
	}

	// Load model from assets
	if (scene != nullptr && scene->HasMeshes())
	{
		LOG(LOG_TYPE::SUCCESS, "IMPORTING MODEL TO PROJECT: %s", resource->GetAssetsFile().c_str());

		node = scene->mRootNode;

		std::vector<std::string> matUuid = GetMaterials(scene->mMaterials, scene->mNumMaterials, resource, scene);
		parent.reset(GenerateGameObjects(node, scene, matUuid, nullptr, *resource, nextMesh));
	}


	if (parent != nullptr)
	{
		// Save model to Project/Model
		nlohmann::JsonData data;
		std::vector<nlohmann::ordered_json> goPool;

		SaveGameObjects(parent.get(), goPool);
		data.data.emplace("Model", goPool);

		std::string savePath = PROJECT_MODELS;
		savePath += "/";
		savePath += LS_UUID::Generate();
		savePath += ".mdl";

		GameFiles::Replace(savePath, data.data.dump(4));
		resource->SetProjectFile(savePath);
		resource->ReleaseRig();
		TrimMeshes(*resource, nextMesh);
	}
}

void MeshImporter::SaveAnimated(Animation::Model& model, ResourceModel* resource)
{
	auto root = std::make_unique<GameObject>(std::filesystem::path(resource->GetAssetsFile()).stem().string());
	auto* animator = static_cast<ComponentAnimator*>(root->CreateComponent(ANIMATOR));
	animator->settings["model"] = resource->GetUUID();
	auto& rig = model.rig;
	rig.Compress();
	if (!rig.clips.empty()) animator->settings["clip"] = rig.Find("Idle") ? "Idle" : rig.clips.front().name;
	for (size_t i = 0; i < model.parts.size(); ++i)
	{
		auto& part = model.parts[i];
		auto child = std::make_unique<GameObject>(part.name.empty() ? "Mesh" : part.name);
		auto* renderer = static_cast<ComponentMeshRenderer*>(child->CreateComponent(MESH_RENDERER));
		renderer->AssignMaterial(part.material.empty() ? Primitives::DefaultMaterial() : part.material);
		renderer->skinIndex = int(i);
		BindMesh(*resource, i, std::move(part.mesh), *renderer);
		root->AddChildren(child.release());
	}
	std::vector<Animation::Json> rows;
	SaveGameObjects(root.get(), rows);
	Animation::Json data = {{"Model", std::move(rows)}, {"Animation", rig.Write()}};
	auto path = std::string(PROJECT_MODELS) + "/" + LS_UUID::Generate() + ".mdl";
	GameFiles::Replace(path, data.dump());
	resource->SetProjectFile(path);
	resource->ReleaseRig();
	TrimMeshes(*resource, model.parts.size());
}

void MeshImporter::BindMesh(ResourceModel& resource, size_t index, Meshe mesh, ComponentMeshRenderer& renderer)
{
	// Scenes store the mesh UUID independently of the model. Rebuilding the cache must
	// reuse each original import slot, including repeated references to one Assimp mesh.
	auto* pool = ResourceProperties::Instance();
	const bool existing = index < resource.meshes.size();
	auto id = existing ? resource.meshes[index]->GetUUID() : LS_UUID::Generate();
	if (id.empty() || id.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos)
		throw std::runtime_error("Invalid model mesh ID");
	const auto path = std::string(PROJECT_MESHES) + "/" + id + ".mh";
	if (existing && (pool->Find<ResourceMesh>(id.c_str()) != resource.meshes[index] ||
		resource.meshes[index]->modelUuid != resource.GetUUID()))
		throw std::runtime_error("Conflicting model mesh ID " + id);
	SaveMesh(mesh, path);
	if (!existing)
	{
		auto added = std::make_unique<ResourceMesh>(id);
		added->modelUuid = resource.GetUUID();
		if (resource.meshes.size() == resource.meshes.capacity())
			resource.meshes.reserve(resource.meshes.size() * 2 + 1);
		if (!pool->resources.emplace(id, added.get()).second)
			throw std::runtime_error("Conflicting model mesh ID " + id);
		resource.meshes.push_back(added.release());
	}
	auto* slot = resource.meshes[index];
	slot->SetAssetsFile(resource.GetAssetsFile());
	slot->SetProjectFile(path);
	// A scene or LOD can still hold this resource. The temporary import hierarchy
	// releases only its own reference when it is destroyed.
	if (!slot->meshRenderer)
	{
		slot->meshRenderer = new MeshRenderer(std::move(mesh));
		slot->meshRenderer->uuid = id;
		slot->meshRenderer->modelUuid = resource.GetUUID();
	}
	slot->IncreaseRC();
	renderer.SetResourceMesh(slot);
}

GameObject* MeshImporter::GenerateGameObjects(aiNode* node, const aiScene* scene, const std::vector<std::string>& matUuid,
	GameObject* parent, ResourceModel& resource, size_t& nextMesh)
{
	auto owned = std::make_unique<GameObject>(node->mName.C_Str());
	auto* go = owned.get();

	// GET SET transform
	aiVector3D position;
	aiQuaternion rotation;
	aiVector3D localScale;
	node->mTransformation.Decompose(localScale, rotation, position);

	Quat q = Quat(rotation.x, rotation.y, rotation.z, rotation.w);
	float3 toDeg = q.ToEulerXYZ();
	toDeg.x = math::RadToDeg(toDeg.x);
	toDeg.y = math::RadToDeg(toDeg.y);
	toDeg.z = math::RadToDeg(toDeg.z);

	ComponentTransform* transform = go->GetComponent<ComponentTransform>(TRANSFORM);
	transform->position = float3(position.x, position.y, position.z);
	transform->rotation = toDeg;
	transform->localScale = float3(localScale.x, localScale.y, localScale.z);


	if (node->mNumMeshes >= 1)
	{
		for (uint i = 0; i < node->mNumMeshes; ++i)
		{
			// New Spatial GameObject with MeshRenderer component
			if (node->mMeshes[i] >= scene->mNumMeshes) throw std::runtime_error("Invalid model mesh reference");
			aiMesh* aimesh = scene->mMeshes[node->mMeshes[i]];
			GameObject* meshGo = nullptr;

			if (aimesh->mMaterialIndex >= matUuid.size()) throw std::runtime_error("Invalid model material slot");


			meshGo = go;
			if (node->mNumMeshes != 1)
			{
				meshGo = new GameObject(aimesh->mName.C_Str());
				go->AddChildren(meshGo);
			}

			auto* renderer = static_cast<ComponentMeshRenderer*>(meshGo->CreateComponent(MESH_RENDERER));
			const auto& slot = matUuid[aimesh->mMaterialIndex];
			renderer->AssignMaterial(slot.empty() ? Primitives::DefaultMaterial() : slot);

			BindMesh(resource, nextMesh, GenerateMesh(aimesh, nullptr, scene), *renderer);
			++nextMesh;
		}
	}

	// Recursivnes
	if (node->mNumChildren >= 1)
	{
		for (uint k = 0; k < node->mNumChildren; ++k)
		{
			GenerateGameObjects(node->mChildren[k], scene, matUuid, go, resource, nextMesh);
		}
	}

	// Add GameObject to it's parent
	if (parent == nullptr) parent = go;
	else
	{
		parent->AddChildren(go);
	}

	owned.release();
	return parent;
}

std::vector<std::string> MeshImporter::GetMaterials(aiMaterial* const* materials, unsigned count, ResourceModel* model,
	const aiScene* scene)
{
	std::vector<std::string> slots(count);
	if (!materials) return slots;
	auto* pool = ResourceProperties::Instance();
	std::vector<ProjectFolder*> folders;
	for (ProjectFolder* root : FileSystemProperties::Instance()->AssetRoots())
	{
		IterateForFolders(root, folders);
	}
	std::map<std::string, std::vector<ProjectItem*>> files;
	for (auto* folder : folders)
	{
		for (auto* item : folder->projectItem)
		{
			files[item->name].push_back(item);
		}
	}
	auto lookup = [&](const std::string& filename) -> ProjectItem*
	{
		auto& candidates = files[filename];
		if (candidates.size() > 1) throw std::runtime_error("Ambiguous material mapping for " + filename);
		return candidates.empty() ? nullptr : candidates.front();
	};
	std::vector<ProjectItem*> textures(slots.size());
	std::map<std::string, ProjectItem*> destinations;
	if (model && FileSystemProperties::Instance()->IsAssetPath(model->GetAssetsFile()))
	{
		for (unsigned i = 0; i < count; ++i)
		{
			if (!materials[i]) continue;
			Animation::Surface surface;
			auto& source = *materials[i];
			const bool hasSurface = AssimpUtilities::ReadSurface(source, surface);
			const auto key = "assimp:" + std::to_string(i);
			const bool existing = model->importedMaterials.contains(key);
			const auto initial = existing ?
				model->importedMaterials.at(key).value("Shader", Shader::lit) : Material::InitialShader();
			Material material(surface.name.empty() ? "Material " + std::to_string(i) : surface.name, initial);
			auto bind = [&](aiTextureType type, const std::string& slot)
			{
				aiString path;
				if (source.GetTexture(type, 0, &path) != AI_SUCCESS) return false;
				auto& map = surface.maps[slot];
				if (scene)
				{
					const auto [image, index] = scene->GetEmbeddedTextureAndIndex(path.C_Str());
					if (image)
					{
						map.image = index;
						auto id = ImportMap(*model, slot, map, EmbeddedImage(*image), 0.f);
						if (id.empty()) return false;
						material.Set(slot, TextureReference{id});
						return true;
					}
				}
				auto filename = std::filesystem::path(path.C_Str()).filename().string();
				if (filename.empty()) return false;
				auto* item = lookup(filename);
				if (!item)
				{
					LOG(LOG_TYPE::ATTENTION, "Cannot resolve %s texture '%s' in project assets.", slot.c_str(), filename.c_str());
					return false;
				}
				auto textureId = item->resUuid;
				if (textureId.empty())
				{
					if (item->hasMeta)
						textureId = Json::parse(GameFiles::Read(item->path + ".meta")).at("UUID");
					else
					{
						if (!FileSystemProperties::Instance()->CanUserWrite(item->path)) return false;
						auto texture = std::make_unique<ResourceTexture>(LS_UUID::Generate());
						texture->SetAssetsFile(item->path);
						texture->normalMap = slot == "normalMap";
						texture->linear = texture->normalMap || slot == "occlusionMap";
						texture->sampling = map.sampling;
						texture->mipmaps = map.mipmaps;
						TextureImporter::ImportToProject(texture.get());
						if (texture->GetProjectFile().empty()) return false;
						texture->Save();
						item->hasMeta = true;
						textureId = item->resUuid = texture->GetUUID();
						pool->resources.emplace(item->resUuid, texture.get());
						texture.release();
					}
				}
				material.Set(slot, TextureReference{textureId});
				return true;
			};
			bool textured = bind(aiTextureType_BASE_COLOR, "albedo") || bind(aiTextureType_DIFFUSE, "albedo");
			bind(aiTextureType_NORMALS, "normalMap");
			bind(aiTextureType_AMBIENT_OCCLUSION, "occlusionMap");
			bind(aiTextureType_EMISSIVE, "emissionMap");
			if (surface.maps.contains("metallicRoughness"))
			{
				auto read = [&](const aiString& path) -> std::string
				{
					if (!path.length) return {};
					if (scene)
					{
						auto* image = scene->GetEmbeddedTexture(path.C_Str());
						if (image) return EmbeddedImage(*image);
					}
					const auto filename = fs::path(path.C_Str()).filename().string();
					if (auto* item = lookup(filename)) return GameFiles::Read(item->path);
					LOG(LOG_TYPE::ATTENTION, "Cannot resolve material map '%s' in project assets.", filename.c_str());
					return {};
				};
				aiString metalPath, roughPath;
				source.GetTexture(aiTextureType_METALNESS, 0, &metalPath);
				source.GetTexture(aiTextureType_DIFFUSE_ROUGHNESS, 0, &roughPath);
				auto metal = read(metalPath);
				std::string packed;
				if (metalPath == roughPath) packed = std::move(metal);
				else
				{
					auto rough = read(roughPath);
					if (!metal.empty() || !rough.empty()) packed = DevILUtilities::PackMetallicRoughness(metal, rough);
				}
				if (!packed.empty())
				{
					auto& map = surface.maps.at("metallicRoughness");
					map.image = int(i);
					auto id = ImportMap(*model, "metallicRoughness", map, packed, 0.f);
					if (!id.empty()) material.Set("metallicRoughness", TextureReference{id});
				}
			}
			if (!textured && !hasSurface && !surface.pbr) continue;
			ApplySurface(material, surface, surface.pbr && (!existing || initial == Shader::pbr));
			slots[i] = SaveSurface(*model, key, i, material);
		}
		return slots;
	}
	for (unsigned i = 0; i < slots.size(); ++i)
	{
		aiString path;
		if (!materials[i] || materials[i]->GetTexture(aiTextureType_DIFFUSE, 0, &path) != AI_SUCCESS) continue;
		auto filename = std::filesystem::path(path.C_Str()).filename().string();
		if (filename.empty()) continue;
		auto* texture = lookup(filename);
		auto material = ProjectManager::GetFilename(filename) + ".material";
		if (auto* existing = lookup(material))
		{
			slots[i] = existing->resUuid;
			if (!slots[i].empty() && !pool->Find<ResourceMaterial>(slots[i].c_str()))
			{
				throw std::runtime_error("Invalid material " + existing->path);
			}
		}
		else if (texture)
		{
			auto target = texture->crudePath + material;
			if (ProjectManager::Exists(target)) continue;
			auto [it, inserted] = destinations.emplace(target, texture);
			if (!inserted && it->second != texture) throw std::runtime_error("Ambiguous material " + target);
			textures[i] = texture;
		}
	}
	std::map<ProjectItem*, std::string> created;
	for (unsigned i = 0; i < slots.size(); ++i)
	{
		auto* item = textures[i];
		if (!item) continue;
		if (auto it = created.find(item); it != created.end())
		{
			slots[i] = it->second;
			continue;
		}
		auto* texture = pool->Find<ResourceTexture>(item->resUuid.c_str());
		if (!texture)
		{
			if (!item->resUuid.empty()) throw std::runtime_error("Invalid texture " + item->path);
			auto owned = std::make_unique<ResourceTexture>(LS_UUID::Generate());
			owned->SetAssetsFile(item->path);
			TextureImporter::ImportToProject(owned.get());
			owned->Save();
			item->resUuid = owned->GetUUID();
			item->hasMeta = true;
			pool->resources.emplace(item->resUuid, owned.get());
			texture = owned.release();
		}
		auto name = ProjectManager::GetFilename(item->name);
		Material material(name, Material::InitialShader());
		material.Set("albedo", TextureReference{texture->GetUUID()});
		auto res = std::make_unique<ResourceMaterial>(LS_UUID::Generate());
		material.uuid = res->GetUUID();
		res->SetAssetsFile(item->crudePath + name + ".material");
		GameFiles::Write(res->GetAssetsFile(), material.Save().dump(4));
		res->ImportToProject();
		res->Save();
		slots[i] = created[item] = res->GetUUID();
		pool->resources.emplace(slots[i], res.get());
		res.release();
	}
	return slots;
}

void MeshImporter::IterateForFolders(ProjectFolder* fol, std::vector<ProjectFolder*>& folders)
{
	folders.emplace_back(fol);
	for (int i = 0; i < fol->children.size(); ++i)
	{
		IterateForFolders(fol->children[i], folders);
	}
}

Meshe MeshImporter::GenerateMesh(aiMesh* mesh, Animation::Skin* skin, const aiScene* scene)
{
	Meshe newMesh = Meshe();

	bool hasTex = mesh->HasTextureCoords(0);

	newMesh.numFaces = mesh->mNumFaces;

	// Vertex
	for (uint i = 0; i < mesh->mNumVertices; ++i)
	{
		float3 position = float3(mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z);
		float3 normal = float3::zero;
		float2 textCoords = float2(0.0f, 0.0f);

		if (mesh->HasNormals()) normal = float3(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z);
		if (hasTex) textCoords = float2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y);

		auto& vertex = newMesh.vertices.emplace_back(position, normal, textCoords);
		if (mesh->HasTextureCoords(1))
		{
			const auto& uv = mesh->mTextureCoords[1][i];
			vertex.uv1 = float2(uv.x, uv.y);
		}
		if (mesh->HasVertexColors(0))
		{
			const auto& color = mesh->mColors[0][i];
			vertex.color = float4(color.r, color.g, color.b, color.a);
		}
		if (mesh->HasTangentsAndBitangents())
		{
			const auto& t = mesh->mTangents[i];
			const auto& b = mesh->mBitangents[i];
			const float3 tangent(t.x, t.y, t.z);
			const float sign = normal.Cross(tangent).Dot(float3(b.x, b.y, b.z)) < 0.f ? -1.f : 1.f;
			vertex.tangent = float4(tangent, sign);
		}
	}

	// Index
	if (mesh->HasFaces())
	{
		if (mesh->mNumFaces > UINT32_MAX / 3) throw std::runtime_error("Too many triangles");
		newMesh.indices.resize(mesh->mNumFaces * 3);
		for (uint i = 0; i < mesh->mNumFaces; ++i)
		{
			if (mesh->mFaces[i].mNumIndices != 3)
			{
				throw std::runtime_error("Only triangles can be imported");
			}
			else
			{
				memcpy(&newMesh.indices[i * 3], mesh->mFaces[i].mIndices, 3 * sizeof(uint));
			}
		}
	}

	// Generate AABB
	newMesh.localAABB.SetNegativeInfinity();
	for (auto& vertex : newMesh.vertices)
	{
		newMesh.localAABB.Enclose(vertex.position);
	}
	Validate(newMesh);
	if (!mesh->HasTangentsAndBitangents())
	{
		unsigned channel = 0;
		if (scene && mesh->mMaterialIndex < scene->mNumMaterials && mesh->HasTextureCoords(1))
		{
			aiString path;
			const auto* material = scene->mMaterials[mesh->mMaterialIndex];
			if (material) material->GetTexture(aiTextureType_NORMALS, 0, &path, nullptr, &channel);
		}
		if (hasTex || channel == 1) Animation::GenerateTangents(newMesh, skin, false, channel == 1);
	}

	return newMesh;
}

void MeshImporter::SaveMesh(const Meshe& mesh, const std::string& filePath)
{
	GameFiles::Replace(filePath, EncodeMesh(mesh));
}
