#include "MeshImporter.h"
#include "Tools/NlohmannUtilities.h"
#include "AnimationImport.h"
#include "Tools/AssimpUtilities.h"
#include "ComponentAnimator.h"
#include <memory>
#include <filesystem>
#include <map>
#include <utility>

#include "assimp/cimport.h"
#include "assimp/scene.h"
#include "assimp/postprocess.h"

#pragma comment(lib, "assimp.lib")

#include "GameObject.h"

#include "ComponentTransform.h"
#include "Tools/MathGeoLibUtilities.h"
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
	static aiLogStream stream{[](const char* message, char*)
	{
		OutputDebugStringA(message);
	}, nullptr};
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
		std::filesystem::path source = fs::path(model.GetAssetsFile());
		return (source.parent_path() / source.stem()).generic_string();
	}

	bool MatchesSampler(const Json& meta, const Animation::SurfaceMap& map)
	{
		if (meta.contains("Sampling"))
			return ResourceTexture::ReadSampler(meta) == map.sampling;
		// Old imports used repeat and a single point/linear switch. Do not fork the
		// texture merely to apply the new anisotropy default on a model reimport.
		if (map.sampling.wrapU != TextureWrap::Repeat || map.sampling.wrapV != TextureWrap::Repeat)
			return false;
		const MinFilter previous = map.nearest ? MinFilter::PointMipPoint : MinFilter::LinearMipLinear;
		return map.sampling.minFilter == MinFilter::MatchPointFilter || map.sampling.minFilter == previous;
	}

	// The embedded textures of one material.
	struct MaterialMaps
	{
		ResourceModel& model;
		const Material& material;
		Json previous; // The record of the last import, or null.
		Json images = Json::object(); // A hash of the image in each slot.
	};

	// Updates the texture of the last import, so that it keeps its ID and settings. Returns an empty ID if there is none to keep.
	std::string RefreshMap(const MaterialMaps& maps, const std::string& slot, const std::string& png)
	{
		if (!maps.previous.is_object() || !maps.previous.contains("Maps") || !maps.previous.at("Maps").contains(slot))
			return {};
		const ShaderProperty* property = maps.material.FindSemantic(slot);
		const Json& properties = maps.previous.at("Properties");
		const std::string name = property ? property->name : slot;
		if (!properties.contains(name) || !properties.at(name).is_string())
			return {};
		const std::string id = properties.at(name);
		ResourceTexture* texture = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
		if (!texture || !fs::is_regular_file(texture->GetAssetsFile()))
			return {};
		const Json& last = maps.previous.at("Maps").at(slot);
		const size_t image = std::hash<std::string>{}(png);
		if (last == image)
			return id;
		// A picture that was painted over in the project is not replaced. The new one gets its own file.
		const std::string& path = texture->GetAssetsFile();
		const size_t current = std::hash<std::string>{}(GameFiles::Read(path));
		if (current == image)
			return id;
		if (last != current || !FileSystemProperties::Instance()->CanUserWrite(path))
			return {};
		GameFiles::Replace(path, png);
		TextureImporter::ImportToProject(texture);
		texture->Save();
		return id;
	}

	std::string ImportMap(
		MaterialMaps& maps, const std::string& slot, const Animation::SurfaceMap& map, const std::string& bytes, float cutoff)
	{
		ResourceModel& model = maps.model;
		const bool normal = slot == "normalMap" || slot == "coatNormalMap";
		const bool linear = slot != "albedo" && slot != "emissionMap" && slot != "sheenColorMap";
		std::string name = slot == "albedo" ? "Albedo" : slot;
		std::string stem = BasePath(model) + "_" + name + "_" + std::to_string(map.image);
		FileSystemProperties* files = FileSystemProperties::Instance();
		if (!files->IsAssetPath(stem + ".png"))
			return {};
		std::string png = DevILUtilities::BaseColorPNG(bytes);
		maps.images[slot] = std::hash<std::string>{}(png);
		const std::string kept = RefreshMap(maps, slot, png);
		if (!kept.empty())
			return kept;
		std::string path;
		for (unsigned suffix = 0;; ++suffix)
		{
			if (suffix >= 1024)
				throw std::runtime_error("Too many existing textures for " + stem);
			path = stem + (suffix ? "_" + std::to_string(suffix) : "") + ".png";
			if (!fs::exists(path) && !fs::exists(path + ".meta"))
				break;
			if (!fs::exists(path) || !fs::exists(path + ".meta") || GameFiles::Read(path) != png)
				continue;
			nlohmann::ordered_json meta = Json::parse(GameFiles::Read(path + ".meta"));
			if (meta.value("NormalMap", false) == normal && meta.value("AlphaCutoff", 0.f) == cutoff && meta.value("Linear", false) == linear &&
				meta.value("Nearest", false) == map.nearest && meta.value("Mipmaps", false) == map.mipmaps && MatchesSampler(meta, map))
				return meta.at("UUID");
		}
		if (!files->CanUserWrite(path))
			return {};
		GameFiles::Write(path, png);
		std::unique_ptr<ResourceTexture> texture = std::make_unique<ResourceTexture>(LS_UUID::Generate());
		texture->SetAssetsFile(path);
		texture->SetName(ProjectManager::GetFilename(path));
		texture->linear = linear;
		texture->normalMap = normal;
		texture->alphaCutoff = cutoff;
		texture->nearest = map.nearest;
		texture->sampling = map.sampling;
		texture->mipmaps = map.mipmaps;
		TextureImporter::ImportToProject(texture.get());
		if (texture->GetProjectFile().empty())
			throw std::runtime_error("Cannot import " + path);
		texture->Save();
		std::string id = texture->GetUUID();
		ResourceProperties::Instance()->resources.emplace(id, texture.get());
		texture.release();
		return id;
	}

	std::string EmbeddedImage(const aiTexture& texture)
	{
		if (!texture.pcData || !texture.mWidth)
			throw std::runtime_error("Invalid embedded material texture");
		if (texture.mHeight)
			return DevILUtilities::BgraPNG(texture.mWidth, texture.mHeight, texture.pcData);
		if (texture.mWidth > 128u * 1024 * 1024)
			throw std::runtime_error("Embedded texture is too large");
		return std::string(reinterpret_cast<const char*>(texture.pcData), texture.mWidth);
	}

	const char* ImportShader(const Animation::Surface& surface)
	{
		if (surface.unlit)
			return Shader::unlit;
		if (!surface.layers)
			return Material::InitialShader();
		// In glTF the transmission map multiplies a factor whose default is zero.
		return surface.layers->transmission > 0 ? Shader::glass : Shader::layeredPbr;
	}

	void ApplyLayers(Material& material, const Animation::Surface& surface)
	{
		const Animation::SurfaceLayers& layer = *surface.layers;
		if (material.HasFeature(ShaderFeature::Refraction))
		{
			material.SetSemantic("blendCoverage", float(surface.blend));
		}
		material.SetSemantic("coat", layer.coat);
		material.SetSemantic("coatRoughness", layer.coatRoughness);
		material.SetSemantic("coatNormalScale", layer.coatNormalScale);
		material.SetSemantic("useCoatNormal", float(surface.maps.contains("coatNormalMap")));
		material.SetSemantic("anisotropy", layer.anisotropy);
		material.SetSemantic("anisotropyRotation", layer.anisotropyRotation);
		material.SetSemantic("useAnisotropyMap", float(surface.maps.contains("anisotropyMap")));
		material.SetSemantic("sheen", layer.sheenColor.LengthSq() > 0 ? 1.f : 0.f);
		material.SetSemantic("sheenColor", ShaderValues::ToGamma(float4(layer.sheenColor, 1)));
		material.SetSemantic("sheenRoughness", layer.sheenRoughness);
		material.SetSemantic("transmission", layer.transmission);
		material.SetSemantic("ior", layer.ior);
		material.SetSemantic("thickness", layer.thickness);
		material.SetSemantic("thicknessMapGreen", float(surface.maps.contains("thicknessMap")));
		material.SetSemantic("thicknessInModelUnits", 1.f);
		material.SetSemantic("attenuationColor", ShaderValues::ToGamma(float4(layer.attenuationColor, 1)));
		material.SetSemantic("attenuationDistance", layer.attenuationDistance);
	}

	void ApplySurface(Material& material, const Animation::Surface& surface, bool authoredFactors)
	{
		material.SetSemantic("color", ShaderValues::ToGamma(surface.color));
		MaterialState state;
		if (surface.doubleSided)
			state.cull = Graphics::CullMode::Off;
		if (surface.blend)
		{
			state.blend = Graphics::BlendMode::Alpha;
			state.depthWrite = false;
		}
		material.SetOverrides(state);
		if (surface.unlit)
		{
			material.SetSemantic("vertexColor", 1.f);
		}
		else if (authoredFactors)
		{
			if (surface.layers)
				ApplyLayers(material, surface);
			material.SetSemantic("metallic", surface.metallic);
			material.SetSemantic("roughness", surface.roughness);
			material.SetSemantic("normalScale", surface.normalScale);
			material.SetSemantic("occlusionStrength", surface.occlusionStrength);
			material.SetSemantic("emission", ShaderValues::ToGamma(surface.emission));
		}
		else
			return;
		material.SetSemantic("cutoff", surface.cutoff);
		for (const std::pair<const std::string, Animation::SurfaceMap>& slotEntry : surface.maps)
		{
			const std::string& slot = slotEntry.first;
			const Animation::SurfaceMap& map = slotEntry.second;
			if (surface.unlit && slot != "albedo")
				continue;
			material.SetSemantic(slot + "UV", float(map.uv));
			const std::string prefix = slot == "albedo" ? "uv" : slot;
			material.SetSemantic(prefix + "Transform", map.transform);
			material.SetSemantic(prefix + "Rotation", map.rotation);
		}
	}

	// Update only properties still matching the previous import. An explicit deletion is an edit too.
	void MergeDefaults(Json& current, const Json& previous, const Json& incoming)
	{
		if (current.at("Shader") != previous.at("Shader"))
			return;
		current["Shader"] = incoming.at("Shader");
		for (const char* section : {"Properties", "State"})
		{
			nlohmann::ordered_json& values = current.at(section);
			const nlohmann::ordered_json& old = previous.at(section);
			const nlohmann::ordered_json& next = incoming.at(section);
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : old.items())
			{
				const std::string& key = keyEntry.key();
				const nlohmann::ordered_json& value = keyEntry.value();
				if (!values.contains(key) || values.at(key) != value)
					continue;
				if (next.contains(key))
					values[key] = next.at(key);
				else
					values.erase(key);
			}
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : next.items())
			{
				const std::string& key = keyEntry.key();
				const nlohmann::ordered_json& value = keyEntry.value();
				if (!old.contains(key) && !values.contains(key))
					values[key] = value;
			}
		}
	}

	// Returns the record of the imported images.
	Json BindGltfMaps(
		ResourceModel& resource, const std::string& key, Material& material, const Animation::Model& model, const Animation::Surface& surface)
	{
		MaterialMaps maps{resource, material, resource.importedMaterials.value(key, Json())};
		for (const std::pair<const std::string, Animation::SurfaceMap>& slotEntry : surface.maps)
		{
			const std::string& slot = slotEntry.first;
			const Animation::SurfaceMap& map = slotEntry.second;
			if (surface.unlit && slot != "albedo")
				continue;
			const std::string id = ImportMap(maps, slot, map, model.images.at(map.image), slot == "albedo" ? surface.cutoff : 0.f);
			if (!id.empty())
				material.SetSemantic(slot, TextureReference{id});
		}
		return std::move(maps.images);
	}

	bool RefreshSurface(ResourceModel& model, const std::string& key, Material& material, bool keepMaps,
		const Animation::Model* source = nullptr, int index = -1)
	{
		nlohmann::ordered_json& imports = model.importedMaterials;
		if (!imports.contains(key))
			return false;
		nlohmann::ordered_json& previous = imports.at(key);
		if (!previous.is_object() || previous.value("SourceModel", "") != model.GetUUID())
			return false;
		std::string id = previous.value("UUID", "");
		ResourceMaterial* existing = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
		if (id.empty() || !existing || !existing->Editable())
			return false;
		const std::string& path = existing->GetAssetsFile();
		if (!fs::is_regular_file(path) || !fs::is_regular_file(path + ".meta"))
			return false;
		if (Json::parse(GameFiles::Read(path + ".meta")).value("UUID", "") != id)
			return false;
		nlohmann::ordered_json current = Json::parse(GameFiles::Read(path));
		if (current.value("UUID", "") != id || current.at("Shader") != previous.at("Shader"))
			return false;
		Json images = previous.value("Maps", Json::object());
		if (source)
		{
			if (previous.at("Name") != material.name)
				return false;
			images = BindGltfMaps(model, key, material, *source, source->materials.at(index));
		}
		material.uuid = id;
		nlohmann::ordered_json incoming = material.Save();
		if (keepMaps)
		{
			if (previous.at("Name") != incoming.at("Name") || previous.at("Shader") != incoming.at("Shader"))
				return false;
			for (const NlohmannUtilities::Item<nlohmann::ordered_json>& nameEntry : previous.at("Properties").items())
			{
				const std::string& name = nameEntry.key();
				nlohmann::ordered_json& value = nameEntry.value();
				if (value.is_string())
					incoming["Properties"][name] = value;
			}
		}
		nlohmann::ordered_json merged = current;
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
		incoming["Maps"] = std::move(images);
		previous = std::move(incoming);
		return merged != current;
	}

	std::string SaveSurface(ResourceModel& model, const std::string& key, unsigned slot, Material& material, Json images)
	{
		ResourceProperties* pool = ResourceProperties::Instance();
		FileSystemProperties* files = FileSystemProperties::Instance();
		nlohmann::ordered_json& imports = model.importedMaterials;
		if (imports.contains(key))
		{
			const nlohmann::ordered_json& previous = imports.at(key);
			const std::string id = previous.at("UUID").get<std::string>();
			// A copied model starts with its own mapped materials. Only a later reimport updates those defaults.
			if (!model.GetProjectFile().empty())
				RefreshSurface(model, key, material, false);
			imports.at(key)["Maps"] = std::move(images);
			return id;
		}

		const std::string base = BasePath(model) + "_Material_" + std::to_string(slot);
		std::string path = base + ".material";
		if (!files->IsAssetPath(path) || !files->CanUserWrite(path))
			return {};
		if (fs::exists(path) || fs::exists(path + ".meta"))
		{
			path = base + "_" + LS_UUID::Generate() + ".material";
		}
		material.uuid = LS_UUID::Generate();
		std::unique_ptr<ResourceMaterial> resource = std::make_unique<ResourceMaterial>(material.uuid);
		resource->SetAssetsFile(path);
		nlohmann::ordered_json incoming = material.Save();
		GameFiles::Write(path, incoming.dump(4));
		resource->ImportToProject();
		if (!resource->Problem().empty())
			throw std::runtime_error(resource->Problem());
		resource->Save();
		incoming["SourceModel"] = model.GetUUID();
		incoming["Maps"] = std::move(images);
		imports[key] = std::move(incoming);
		pool->resources.emplace(material.uuid, resource.get());
		resource.release();
		return material.uuid;
	}

	std::string SourceKey(const Animation::Surface& surface, int index, const std::map<std::string, unsigned>& names)
	{
		if (!surface.name.empty() && names.at(surface.name) == 1)
			return "name:" + surface.name;
		return "slot:" + std::to_string(index);
	}

	// Finds the material of the last import by name, because another material can move it to a different slot.
	std::string AssimpKey(const ResourceModel& model, const std::string& name, unsigned slot)
	{
		const Json& imports = model.importedMaterials;
		const std::string key = "assimp:" + std::to_string(slot);
		if (!imports.contains(key) || imports.at(key).value("Name", "") == name)
			return key;
		for (const NlohmannUtilities::Item<const Json>& entry : imports.items())
		{
			if (entry.key().starts_with("assimp:") && entry.value().value("Name", "") == name)
				return entry.key();
		}
		size_t next = imports.size();
		while (imports.contains("assimp:" + std::to_string(next)))
			++next;
		return "assimp:" + std::to_string(next);
	}

	void ImportSurfaces(ResourceModel& resource, Animation::Model& model)
	{
		std::map<std::string, unsigned> names;
		for (const std::pair<const int, Animation::Surface>& indexEntry : model.materials)
		{
			const Animation::Surface& surface = indexEntry.second;
			++names[surface.name];
		}
		std::map<int, std::string> ids;
		for (const std::pair<const int, Animation::Surface>& indexEntry : model.materials)
		{
			const int& index = indexEntry.first;
			const Animation::Surface& surface = indexEntry.second;
			const std::string key = SourceKey(surface, index, names);
			const std::string name = surface.name.empty() ? "Material " + std::to_string(index) : surface.name;
			Material material(name, ImportShader(surface));
			// glTF defaults metallic and roughness to one even with only a base color.
			ApplySurface(material, surface, true);
			Json images = BindGltfMaps(resource, key, material, model, surface);
			ids[index] = SaveSurface(resource, key, index, material, std::move(images));
		}
		for (Animation::Part& part : model.parts)
			if (part.sourceMaterial >= 0)
				part.material = ids.at(part.sourceMaterial);
	}
}

void MeshImporter::SetSurface(Material& material, const Animation::Surface& surface)
{
	ApplySurface(material, surface, surface.pbr);
}

size_t MeshImporter::ReimportMaterials(ResourceModel& resource)
{
	FileSystemProperties* files = FileSystemProperties::Instance();
	const std::string& path = resource.GetAssetsFile();
	if (resource.importedMaterials.empty() || !files->IsAssetPath(path) || !files->CanUserWrite(path))
		return 0;
	if (!std::filesystem::is_regular_file(path + ".meta"))
		return 0;
	nlohmann::ordered_json metadata = Json::parse(GameFiles::Read(path + ".meta"));
	if (metadata.value("UUID", "") != resource.GetUUID() || !metadata.contains("Imported Materials") ||
		metadata.at("Imported Materials") != resource.importedMaterials)
		return 0;
	std::string extension = std::filesystem::path(path).extension().string();
	std::ranges::transform(extension, extension.begin(), [](unsigned char ch)
	{
		return char(std::tolower(ch));
	});
	size_t updated = 0;
	auto refresh = [&](const std::string& key, int index, Animation::Surface& surface, const Animation::Model* source = nullptr)
	{
		if (!resource.importedMaterials.contains(key))
			return;
		nlohmann::ordered_json& previous = resource.importedMaterials.at(key);
		if (!previous.is_object() || previous.value("SourceModel", "") != resource.GetUUID())
			return;
		const std::string name = surface.name.empty() ? "Material " + std::to_string(index) : surface.name;
		Material material(name, ImportShader(surface));
		ApplySurface(material, surface, source || surface.pbr);
		if (RefreshSurface(resource, key, material, !source, source, index))
			++updated;
	};
	const nlohmann::ordered_json baseline = resource.importedMaterials;
	if (extension == ".gltf" || extension == ".glb")
	{
		Animation::Model model = Animation::ReadGltf(path);
		std::map<std::string, unsigned> names;
		for (const std::pair<const int, Animation::Surface>& indexEntry : model.materials)
		{
			const Animation::Surface& surface = indexEntry.second;
			++names[surface.name];
		}
		for (std::pair<const int, Animation::Surface>& indexEntry : model.materials)
		{
			const int& index = indexEntry.first;
			Animation::Surface& surface = indexEntry.second;
			refresh(SourceKey(surface, index, names), index, surface, &model);
		}
	}
	else
	{
		AssimpUtilities::Scene scene = AssimpUtilities::Import(path);
		for (unsigned i = 0; i < scene->mNumMaterials; ++i)
		{
			Animation::Surface surface;
			AssimpUtilities::ReadSurface(*scene->mMaterials[i], surface);
			refresh(AssimpKey(resource, surface.name.empty() ? "Material " + std::to_string(i) : surface.name, i), i, surface);
		}
	}
	if (resource.importedMaterials != baseline)
		resource.Save();
	return updated;
}

namespace
{
	void TrimMeshes(ResourceModel& model, size_t count)
	{
		std::map<std::string, Resource*>& pool = ResourceProperties::Instance()->resources;
		while (model.meshes.size() > count)
		{
			ResourceMesh* mesh = model.meshes.back();
			model.meshes.pop_back();
			// A live renderer retains its old data until the resource pool is released.
			if (mesh->GetRC())
				continue;
			std::map<std::string, Resource*>::iterator entry = pool.find(mesh->GetUUID());
			if (entry != pool.end() && entry->second == mesh)
			{
				pool.erase(entry);
				mesh->CleanInstance();
				delete mesh;
			}
		}
	}

	// A mesh that placed objects refer to.
	struct MeshSlot
	{
		std::string name;
		std::string id;
		int skin = 0;
	};

	std::vector<MeshSlot> ImportedSlots(const ResourceModel& model)
	{
		std::vector<MeshSlot> slots;
		for (const ResourceMesh* mesh : model.meshes)
			slots.push_back({"", mesh->GetUUID(), int(slots.size())});
		if (slots.empty() || model.GetProjectFile().empty() || !ProjectManager::Exists(model.GetProjectFile()))
			return slots;
		const Json cache = Json::parse(GameFiles::Load(model.GetProjectFile()));
		for (const Json& row : cache.at("Model"))
		{
			for (const Json& component : row.at("Components"))
			{
				if (component.at("Type") != MESH_RENDERER)
					continue;
				const std::vector<MeshSlot>::iterator slot = std::ranges::find(slots, component.value("Mesh Uuid", ""), &MeshSlot::id);
				if (slot == slots.end())
					continue;
				slot->name = row.at("Name");
				slot->skin = component.value("Skin", slot->skin);
			}
		}
		return slots;
	}

	// Gives each mesh of the source file the slot that it had in the last import, so that placed objects keep their mesh.
	std::vector<MeshSlot> MatchSlots(const ResourceModel& model, const std::vector<std::string>& names)
	{
		std::vector<MeshSlot> previous = ImportedSlots(model);
		// With the same number of meshes, one without a match was most likely renamed.
		const bool renamed = previous.size() == names.size();
		int nextSkin = 0;
		for (const MeshSlot& slot : previous)
			nextSkin = std::max(nextSkin, slot.skin + 1);
		std::vector<MeshSlot> slots(names.size());
		for (const bool byName : {true, false})
		{
			for (size_t i = 0; i < names.size(); ++i)
			{
				if (!slots[i].id.empty())
					continue;
				const std::vector<MeshSlot>::iterator match = std::ranges::find_if(previous, [&](const MeshSlot& slot)
				{
					if (slot.id.empty())
						return false;
					return byName ? slot.name == names[i] : renamed || slot.name.empty();
				});
				if (match != previous.end())
					slots[i] = std::exchange(*match, {});
			}
		}
		for (MeshSlot& slot : slots)
		{
			if (!slot.id.empty())
				continue;
			slot.id = LS_UUID::Generate();
			slot.skin = nextSkin++;
		}
		return slots;
	}

	// Sorts the meshes like the source file and releases those that it no longer has.
	void KeepMeshes(ResourceModel& model, const std::vector<MeshSlot>& slots)
	{
		for (size_t i = 0; i < slots.size(); ++i)
		{
			const std::vector<ResourceMesh*>::iterator mesh = std::ranges::find(model.meshes, slots[i].id, &ResourceMesh::GetUUID);
			std::iter_swap(model.meshes.begin() + i, mesh);
		}
		TrimMeshes(model, slots.size());
	}

	std::string MeshName(const aiNode& node, const aiMesh& mesh)
	{
		return node.mNumMeshes == 1 ? node.mName.C_Str() : mesh.mName.C_Str();
	}

	// Lists the meshes in the order of GenerateGameObjects.
	void CollectMeshNames(const aiNode& node, const aiScene& scene, std::vector<std::string>& names)
	{
		for (unsigned i = 0; i < node.mNumMeshes; ++i)
		{
			if (node.mMeshes[i] >= scene.mNumMeshes)
				throw std::runtime_error("Invalid model mesh reference");
			names.push_back(MeshName(node, *scene.mMeshes[node.mMeshes[i]]));
		}
		for (unsigned i = 0; i < node.mNumChildren; ++i)
			CollectMeshNames(*node.mChildren[i], scene, names);
	}
}

void MeshImporter::ImportToProject(ResourceModel* resource)
{
	ImportModel(resource, std::string(PROJECT_MODELS) + "/" + LS_UUID::Generate() + ".mdl");
}

void MeshImporter::ReimportModel(ResourceModel& resource)
{
	const std::string path = resource.GetProjectFile();
	const std::filesystem::path cache(path);
	const std::string id = cache.stem().string();
	if (cache.parent_path() != PROJECT_MODELS || cache.extension() != ".mdl" || id.size() != 36 ||
		id.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos)
	{
		throw std::runtime_error("Invalid model cache path");
	}
	ImportModel(&resource, path);
	resource.Save();
	Resource::NotifyChanged();
}

void MeshImporter::ImportModel(ResourceModel* resource, const std::string& path)
{
	const size_t previous = resource->meshes.size();
	try
	{
		std::string extension = std::filesystem::path(resource->GetAssetsFile()).extension().string();
		std::ranges::transform(extension, extension.begin(), [](unsigned char ch)
		{
			return char(std::tolower(ch));
		});
		if (extension == ".gltf" || extension == ".glb")
		{
			Animation::Model model = Animation::ReadGltf(resource->GetAssetsFile());
			ImportSurfaces(*resource, model);
			SaveAnimated(model, resource, path);
			return;
		}
		std::unique_ptr<GameObject> parent;
		std::vector<MeshSlot> slots;
		// GlobalScale converts the unit that the file declares to metres.
		AssimpUtilities::Scene imported = AssimpUtilities::Import(resource->GetAssetsFile());
		const aiScene* scene = imported.get();
		aiNode* node = nullptr;
		if (!scene || !scene->mRootNode)
			throw std::runtime_error(aiGetErrorString());
		bool animated = scene->HasAnimations();
		for (unsigned i = 0; i < scene->mNumMeshes; ++i)
		{
			aiMesh* mesh = scene->mMeshes[i];
			if (mesh->HasBones() || mesh->mNumAnimMeshes)
				animated = true;
		}
		if (animated)
		{
			Animation::Model model;
			model.rig = Animation::ImportRig(*scene, resource->GetAssetsFile());
			std::vector<std::string> materials = GetMaterials(scene->mMaterials, scene->mNumMaterials, resource, scene);
			for (unsigned i = 0; i < scene->mNumMeshes; ++i)
			{
				aiMesh* mesh = scene->mMeshes[i];
				model.parts.push_back({mesh->mName.C_Str(), GenerateMesh(mesh, &model.rig.skins.at(i), scene), materials.at(mesh->mMaterialIndex)});
			}
			SaveAnimated(model, resource, path);
			return;
		}

		// Load model from assets
		if (scene != nullptr && scene->HasMeshes())
		{
			LOG(LOG_TYPE::SUCCESS, "IMPORTING MODEL TO PROJECT: %s", resource->GetAssetsFile().c_str());

			node = scene->mRootNode;

			std::vector<std::string> matUuid = GetMaterials(scene->mMaterials, scene->mNumMaterials, resource, scene);
			std::vector<std::string> names;
			CollectMeshNames(*node, *scene, names);
			slots = MatchSlots(*resource, names);
			std::deque<std::string> meshIds;
			for (const MeshSlot& slot : slots)
				meshIds.push_back(slot.id);
			parent.reset(GenerateGameObjects(node, scene, matUuid, nullptr, *resource, meshIds));
		}

		if (parent != nullptr)
		{
			// Save model to Project/Model
			nlohmann::JsonData data;
			std::vector<nlohmann::ordered_json> goPool;

			SaveGameObjects(parent.get(), goPool);
			data.data.emplace("Model", goPool);

			GameFiles::Replace(path, data.data.dump(4));
			resource->SetProjectFile(path);
			resource->ModelImported();
			KeepMeshes(*resource, slots);
		}
		else
		{
			throw std::runtime_error("Model has no meshes");
		}
	}
	catch (...)
	{
		TrimMeshes(*resource, previous);
		throw;
	}
}

void MeshImporter::SaveAnimated(Animation::Model& model, ResourceModel* resource, const std::string& path)
{
	std::unique_ptr<GameObject> root = std::make_unique<GameObject>(std::filesystem::path(resource->GetAssetsFile()).stem().string());
	ComponentAnimator* animator = static_cast<ComponentAnimator*>(root->CreateComponent(ANIMATOR));
	animator->settings["model"] = resource->GetUUID();
	Animation::Rig& rig = model.rig;
	rig.Compress();
	if (!rig.clips.empty())
		animator->settings["clip"] = rig.Find("Idle") ? "Idle" : rig.clips.front().name;
	std::vector<std::string> names;
	for (const Animation::Part& part : model.parts)
		names.push_back(part.name.empty() ? "Mesh" : part.name);
	const std::vector<MeshSlot> slots = MatchSlots(*resource, names);
	// Placed objects store the number of their skin, so a removed part leaves an empty one behind.
	std::vector<Animation::Skin> skins = std::move(rig.skins);
	rig.skins.clear();
	for (size_t i = 0; i < model.parts.size(); ++i)
	{
		Animation::Part& part = model.parts[i];
		const MeshSlot& slot = slots[i];
		if (rig.skins.size() <= size_t(slot.skin))
			rig.skins.resize(slot.skin + 1);
		rig.skins[slot.skin] = std::move(skins.at(i));
		std::unique_ptr<GameObject> child = std::make_unique<GameObject>(names[i]);
		ComponentMeshRenderer* renderer = static_cast<ComponentMeshRenderer*>(child->CreateComponent(MESH_RENDERER));
		renderer->AssignMaterial(part.material.empty() ? Primitives::DefaultMaterial() : part.material);
		renderer->skinIndex = slot.skin;
		BindMesh(*resource, slot.id, std::move(part.mesh), *renderer);
		root->AddChildren(child.release());
	}
	std::vector<Animation::Json> rows;
	SaveGameObjects(root.get(), rows);
	Animation::Json data = {{"Model", std::move(rows)}, {"Animation", rig.Write()}};
	GameFiles::Replace(path, data.dump());
	resource->SetProjectFile(path);
	resource->ModelImported();
	KeepMeshes(*resource, slots);
}

void MeshImporter::BindMesh(ResourceModel& resource, const std::string& id, Meshe mesh, ComponentMeshRenderer& renderer)
{
	// Scenes store the mesh UUID independently of the model. Rebuilding the cache must
	// reuse each original import slot, including repeated references to one Assimp mesh.
	ResourceProperties* pool = ResourceProperties::Instance();
	const std::vector<ResourceMesh*>::iterator existing = std::ranges::find(resource.meshes, id, &ResourceMesh::GetUUID);
	ResourceMesh* slot = existing == resource.meshes.end() ? nullptr : *existing;
	if (id.empty() || id.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos)
		throw std::runtime_error("Invalid model mesh ID");
	const std::string path = std::string(PROJECT_MESHES) + "/" + id + ".mh";
	if (slot && (pool->Find<ResourceMesh>(id.c_str()) != slot || slot->modelUuid != resource.GetUUID()))
		throw std::runtime_error("Conflicting model mesh ID " + id);
	SaveMesh(mesh, path);
	if (!slot)
	{
		std::unique_ptr<ResourceMesh> added = std::make_unique<ResourceMesh>(id);
		added->modelUuid = resource.GetUUID();
		if (resource.meshes.size() == resource.meshes.capacity())
			resource.meshes.reserve(resource.meshes.size() * 2 + 1);
		if (!pool->resources.emplace(id, added.get()).second)
			throw std::runtime_error("Conflicting model mesh ID " + id);
		slot = added.release();
		resource.meshes.push_back(slot);
	}
	slot->SetAssetsFile(resource.GetAssetsFile());
	slot->SetProjectFile(path);
	// A scene or LOD can still hold this resource. The temporary import hierarchy
	// releases only its own reference when it is destroyed.
	if (slot->meshRenderer)
	{
		slot->meshRenderer->ReplaceGeometry(std::move(mesh));
	}
	else
	{
		slot->meshRenderer = new MeshRenderer(std::move(mesh));
		slot->meshRenderer->uuid = id;
		slot->meshRenderer->modelUuid = resource.GetUUID();
	}
	slot->IncreaseRC();
	renderer.SetResourceMesh(slot);
}

GameObject* MeshImporter::GenerateGameObjects(
	aiNode* node, const aiScene* scene, const std::vector<std::string>& matUuid, GameObject* parent, ResourceModel& resource,
	std::deque<std::string>& meshIds)
{
	std::unique_ptr<GameObject> owned = std::make_unique<GameObject>(node->mName.C_Str());
	GameObject* go = owned.get();

	// GET SET transform
	aiVector3D position;
	aiQuaternion rotation;
	aiVector3D localScale;
	node->mTransformation.Decompose(localScale, rotation, position);

	Quat q = Quat(rotation.x, rotation.y, rotation.z, rotation.w);

	ComponentTransform* transform = go->GetComponent<ComponentTransform>(TRANSFORM);
	transform->position = MathGeoLibUtilities::MirrorX(float3(position.x, position.y, position.z));
	transform->rotation = MathGeoLibUtilities::ToEulerDegrees(MathGeoLibUtilities::MirrorX(q));
	transform->localScale = float3(localScale.x, localScale.y, localScale.z);

	if (node->mNumMeshes >= 1)
	{
		for (uint i = 0; i < node->mNumMeshes; ++i)
		{
			// New Spatial GameObject with MeshRenderer component
			if (node->mMeshes[i] >= scene->mNumMeshes)
				throw std::runtime_error("Invalid model mesh reference");
			aiMesh* aimesh = scene->mMeshes[node->mMeshes[i]];
			GameObject* meshGo = nullptr;

			if (aimesh->mMaterialIndex >= matUuid.size())
				throw std::runtime_error("Invalid model material slot");

			meshGo = go;
			if (node->mNumMeshes != 1)
			{
				meshGo = new GameObject(MeshName(*node, *aimesh));
				go->AddChildren(meshGo);
			}

			ComponentMeshRenderer* renderer = static_cast<ComponentMeshRenderer*>(meshGo->CreateComponent(MESH_RENDERER));
			const std::string& slot = matUuid[aimesh->mMaterialIndex];
			renderer->AssignMaterial(slot.empty() ? Primitives::DefaultMaterial() : slot);

			BindMesh(resource, meshIds.front(), GenerateMesh(aimesh, nullptr, scene), *renderer);
			meshIds.pop_front();
		}
	}

	// Recursivnes
	if (node->mNumChildren >= 1)
	{
		for (uint k = 0; k < node->mNumChildren; ++k)
		{
			GenerateGameObjects(node->mChildren[k], scene, matUuid, go, resource, meshIds);
		}
	}

	// Add GameObject to it's parent
	if (parent == nullptr)
		parent = go;
	else
	{
		parent->AddChildren(go);
	}

	owned.release();
	return parent;
}

std::vector<std::string> MeshImporter::GetMaterials(aiMaterial* const* materials, unsigned count, ResourceModel* model, const aiScene* scene)
{
	std::vector<std::string> slots(count);
	if (!materials)
		return slots;
	ResourceProperties* pool = ResourceProperties::Instance();
	std::vector<ProjectFolder*> folders;
	for (ProjectFolder* root : FileSystemProperties::Instance()->AssetRoots())
	{
		IterateForFolders(root, folders);
	}
	std::map<std::string, std::vector<ProjectItem*>> files;
	for (ProjectFolder* folder : folders)
	{
		for (ProjectItem* item : folder->projectItem)
		{
			files[item->name].push_back(item);
		}
	}
	auto lookup = [&](const std::string& filename) -> ProjectItem*
	{
		std::vector<ProjectItem*>& candidates = files[filename];
		if (candidates.size() > 1)
			throw std::runtime_error("Ambiguous material mapping for " + filename);
		return candidates.empty() ? nullptr : candidates.front();
	};
	auto lookupTexture = [&](const std::string& filename) -> ProjectItem*
	{
		if (ProjectItem* item = lookup(filename))
			return item;
		// Vault imports preserve the original name when converting PSD or JPEG maps to PNG.
		const std::string ext = fs::path(filename).extension().string();
		if (ext.empty() || ModuleResources::GetResourceType(ext.substr(1)) != RESOURCE_TYPE::UNKNOWN)
			return nullptr;
		return lookup(filename + ".png");
	};
	std::vector<ProjectItem*> textures(slots.size());
	std::map<std::string, ProjectItem*> destinations;
	if (model && FileSystemProperties::Instance()->IsAssetPath(model->GetAssetsFile()))
	{
		for (unsigned i = 0; i < count; ++i)
		{
			if (!materials[i])
				continue;
			Animation::Surface surface;
			aiMaterial& source = *materials[i];
			const bool hasSurface = AssimpUtilities::ReadSurface(source, surface);
			const std::string name = surface.name.empty() ? "Material " + std::to_string(i) : surface.name;
			const std::string key = AssimpKey(*model, name, i);
			Material material(name, ImportShader(surface));
			MaterialMaps maps{*model, material, model->importedMaterials.value(key, Json())};
			auto bind = [&](aiTextureType type, const std::string& slot)
			{
				aiString path;
				if (source.GetTexture(type, 0, &path) != AI_SUCCESS)
					return false;
				Animation::SurfaceMap& map = surface.maps[slot];
				if (scene)
				{
					const std::pair<const aiTexture*, int> imagePair = scene->GetEmbeddedTextureAndIndex(path.C_Str());
					const aiTexture* const& image = imagePair.first;
					const int& index = imagePair.second;
					if (image)
					{
						map.image = index;
						std::string id = ImportMap(maps, slot, map, EmbeddedImage(*image), 0.f);
						if (id.empty())
							return false;
						material.SetSemantic(slot, TextureReference{id});
						return true;
					}
				}
				std::string filename = std::filesystem::path(path.C_Str()).filename().string();
				if (filename.empty())
					return false;
				ProjectItem* item = lookupTexture(filename);
				if (!item)
				{
					LOG(LOG_TYPE::ATTENTION, "Cannot resolve %s texture '%s' in project assets.", slot.c_str(), filename.c_str());
					return false;
				}
				std::string textureId = item->resUuid;
				if (textureId.empty())
				{
					if (item->hasMeta)
						textureId = Json::parse(GameFiles::Read(item->path + ".meta")).at("UUID");
					else
					{
						if (!FileSystemProperties::Instance()->CanUserWrite(item->path))
							return false;
						std::unique_ptr<ResourceTexture> texture = std::make_unique<ResourceTexture>(LS_UUID::Generate());
						texture->SetAssetsFile(item->path);
						texture->normalMap = slot == "normalMap";
						texture->linear = texture->normalMap || slot == "occlusionMap";
						texture->sampling = map.sampling;
						texture->mipmaps = map.mipmaps;
						TextureImporter::ImportToProject(texture.get());
						if (texture->GetProjectFile().empty())
							return false;
						texture->Save();
						item->hasMeta = true;
						textureId = item->resUuid = texture->GetUUID();
						pool->resources.emplace(item->resUuid, texture.get());
						texture.release();
					}
				}
				material.SetSemantic(slot, TextureReference{textureId});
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
					if (!path.length)
						return {};
					if (scene)
					{
						const aiTexture* image = scene->GetEmbeddedTexture(path.C_Str());
						if (image)
							return EmbeddedImage(*image);
					}
					const std::string filename = fs::path(path.C_Str()).filename().string();
					if (ProjectItem* item = lookupTexture(filename))
						return GameFiles::Read(item->path);
					LOG(LOG_TYPE::ATTENTION, "Cannot resolve material map '%s' in project assets.", filename.c_str());
					return {};
				};
				aiString metalPath, roughPath;
				source.GetTexture(aiTextureType_METALNESS, 0, &metalPath);
				source.GetTexture(aiTextureType_DIFFUSE_ROUGHNESS, 0, &roughPath);
				std::string metal = read(metalPath);
				std::string packed;
				if (metalPath == roughPath)
					packed = std::move(metal);
				else
				{
					std::string rough = read(roughPath);
					if (!metal.empty() || !rough.empty())
						packed = DevILUtilities::PackMetallicRoughness(metal, rough);
				}
				if (!packed.empty())
				{
					Animation::SurfaceMap& map = surface.maps.at("metallicRoughness");
					map.image = int(i);
					std::string id = ImportMap(maps, "metallicRoughness", map, packed, 0.f);
					if (!id.empty())
						material.SetSemantic("metallicRoughness", TextureReference{id});
				}
			}
			if (!textured && !hasSurface && !surface.pbr)
				continue;
			ApplySurface(material, surface, surface.pbr);
			slots[i] = SaveSurface(*model, key, i, material, std::move(maps.images));
		}
		return slots;
	}
	for (unsigned i = 0; i < slots.size(); ++i)
	{
		aiString path;
		if (!materials[i] || materials[i]->GetTexture(aiTextureType_DIFFUSE, 0, &path) != AI_SUCCESS)
			continue;
		std::string filename = std::filesystem::path(path.C_Str()).filename().string();
		if (filename.empty())
			continue;
		ProjectItem* texture = lookupTexture(filename);
		std::string material = ProjectManager::GetFilename(filename) + ".material";
		if (ProjectItem* existing = lookup(material))
		{
			slots[i] = existing->resUuid;
			if (!slots[i].empty() && !pool->Find<ResourceMaterial>(slots[i].c_str()))
			{
				throw std::runtime_error("Invalid material " + existing->path);
			}
		}
		else if (texture)
		{
			std::string target = texture->crudePath + material;
			if (ProjectManager::Exists(target))
				continue;
			std::pair<std::map<std::string, ProjectItem*>::iterator, bool> itPair = destinations.emplace(target, texture);
			std::map<std::string, ProjectItem*>::iterator& it = itPair.first;
			bool& inserted = itPair.second;
			if (!inserted && it->second != texture)
				throw std::runtime_error("Ambiguous material " + target);
			textures[i] = texture;
		}
	}
	std::map<ProjectItem*, std::string> created;
	for (unsigned i = 0; i < slots.size(); ++i)
	{
		ProjectItem* item = textures[i];
		if (!item)
			continue;
		if (std::map<ProjectItem*, std::string>::iterator it = created.find(item); it != created.end())
		{
			slots[i] = it->second;
			continue;
		}
		ResourceTexture* texture = pool->Find<ResourceTexture>(item->resUuid.c_str());
		if (!texture)
		{
			if (!item->resUuid.empty())
				throw std::runtime_error("Invalid texture " + item->path);
			std::unique_ptr<ResourceTexture> owned = std::make_unique<ResourceTexture>(LS_UUID::Generate());
			owned->SetAssetsFile(item->path);
			TextureImporter::ImportToProject(owned.get());
			owned->Save();
			item->resUuid = owned->GetUUID();
			item->hasMeta = true;
			pool->resources.emplace(item->resUuid, owned.get());
			texture = owned.release();
		}
		std::string name = ProjectManager::GetFilename(item->name);
		Material material(name, Material::InitialShader());
		material.SetSemantic("albedo", TextureReference{texture->GetUUID()});
		std::unique_ptr<ResourceMaterial> res = std::make_unique<ResourceMaterial>(LS_UUID::Generate());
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

Meshe MeshImporter::GenerateMesh(aiMesh* mesh, Animation::Skin* skin, const aiScene* scene, bool logWarnings)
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

		if (mesh->HasNormals())
			normal = float3(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z);
		if (hasTex)
			textCoords = float2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y);

		Vertex& vertex = newMesh.vertices.emplace_back(position, normal, textCoords);
		if (mesh->HasTextureCoords(1))
		{
			const aiVector3t<float>& uv = mesh->mTextureCoords[1][i];
			vertex.uv1 = float2(uv.x, uv.y);
		}
		if (mesh->HasVertexColors(0))
		{
			const aiColor4t<float>& color = mesh->mColors[0][i];
			vertex.color = float4(color.r, color.g, color.b, color.a);
		}
		if (mesh->HasTangentsAndBitangents())
		{
			const aiVector3t<float>& t = mesh->mTangents[i];
			const aiVector3t<float>& b = mesh->mBitangents[i];
			const float3 tangent(t.x, t.y, t.z);
			const float sign = normal.Cross(tangent).Dot(float3(b.x, b.y, b.z)) < 0.f ? -1.f : 1.f;
			vertex.tangent = float4(tangent, sign);
		}
	}

	// Index
	if (mesh->HasFaces())
	{
		if (mesh->mNumFaces > UINT32_MAX / 3)
			throw std::runtime_error("Too many triangles");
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
	for (Vertex& vertex : newMesh.vertices)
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
			const aiMaterial* material = scene->mMaterials[mesh->mMaterialIndex];
			if (material)
				material->GetTexture(aiTextureType_NORMALS, 0, &path, nullptr, &channel);
		}
		if (hasTex || channel == 1)
			Animation::GenerateTangents(newMesh, skin, false, channel == 1, logWarnings);
	}

	Animation::MirrorX(newMesh);
	return newMesh;
}

void MeshImporter::SaveMesh(const Meshe& mesh, const std::string& filePath)
{
	GameFiles::Replace(filePath, EncodeMesh(mesh));
}
