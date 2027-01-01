#include "EmberMaterials.h"
#include "Tools/NlohmannUtilities.h"
#include "ComponentMeshRenderer.h"
#include "EmberActions.h"
#include "Material.h"
#include "MaterialEditor.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ResourceMaterial.h"
#include "ResourceShader.h"
#include "ResourceTexture.h"
#include "ShaderManager.h"
#include "TextureLease.h"

namespace
{
	using Json = nlohmann::json;

	bool AIAccessible(const std::string& path, unsigned required = FolderAccess::AIRead)
	{
		const FileSystemProperties& fs = *FileSystemProperties::Instance();
		return !fs.IsProjectPath(path) || (fs.AccessOf(path) & required) == required;
	}

	template<class T> T* FindAsset(const std::string& name, RESOURCE_TYPE type)
	{
		ResourceProperties* resources = ResourceProperties::Instance();
		if (T* resource = resources->Find<T>(name.c_str()))
		{
			if (resource->GetType() == type && AIAccessible(resource->GetAssetsFile()))
			{
				return resource;
			}
		}
		for (T* resource : resources->GetResourcePool<T>(type))
		{
			if (resource->GetAssetsFile() == name && AIAccessible(name))
			{
				return resource;
			}
		}
		return nullptr;
	}

	Json DescribeState(const Graphics::RenderState& state)
	{
		return {{"blend", MaterialFormat::BlendName(state.blend)}, {"cull", MaterialFormat::CullName(state.cull)},
			{"depthWrite", state.depthWrite}};
	}

	Json DescribeProperty(const ShaderProperty& property)
	{
		Json result = {{"name", property.name}, {"label", property.label}, {"type", ShaderValues::TypeName(property.type)},
			{"default", ShaderValues::Write(property.initial)}};
		if (property.type == PropertyType::Range)
			result["range"] = {property.minimum, property.maximum};
		if (!property.semantic.empty())
			result["semantic"] = property.semantic;
		return result;
	}

	float ReadNumber(const Json& value, const std::string& name)
	{
		if (value.is_boolean())
			return value.get<bool>() ? 1.f : 0.f;
		if (!value.is_number())
			throw Ember::EditorIssue("Property '" + name + "' needs a number.");
		return value.get<float>();
	}

	ShaderValue ReadValue(const ShaderProperty& property, const Json& value)
	{
		if (property.type == PropertyType::Texture)
		{
			if (!value.is_string())
				throw Ember::EditorIssue("Property '" + property.name + "' needs a texture path, or white, black, gray or bump.");
			const std::string name = value.get<std::string>();
			if (TextureLease::IsBuiltin(name))
				return TextureReference{name};
			Resource* texture = FindAsset<ResourceTexture>(name, RESOURCE_TYPE::TEXTURE);
			if (!texture)
				texture = FindAsset<Resource>(name, RESOURCE_TYPE::RENDER_TEXTURE);
			if (!texture)
				throw Ember::EditorIssue("Unknown texture for property '" + property.name + "'. Look it up with assets.");
			return TextureReference{texture->GetUUID()};
		}
		if (property.type == PropertyType::Color || property.type == PropertyType::Vector)
		{
			const bool opaque = property.type == PropertyType::Color && value.is_array() && value.size() == 3;
			if (!value.is_array() || (value.size() != 4 && !opaque))
			{
				throw Ember::EditorIssue("Property '" + property.name + "' needs an array of four numbers.");
			}
			float4 result(0, 0, 0, 1);
			for (size_t i = 0; i < value.size(); ++i)
			{
				result[int(i)] = ReadNumber(value[i], property.name);
			}
			return result;
		}
		const float number = ReadNumber(value, property.name);
		if (property.type == PropertyType::Int)
			return int(number);
		if (property.type == PropertyType::Toggle)
			return number != 0 ? 1 : 0;
		if (property.type == PropertyType::Range && (number < property.minimum || number > property.maximum))
		{
			throw Ember::EditorIssue("Property '" + property.name + "' is outside its range. Look it up with shaders.");
		}
		return number;
	}

	void ApplyState(Material& material, const Json& args)
	{
		MaterialState state = material.Overrides();
		if (args.value("resetState", false))
			state = {};
		if (args.contains("blend"))
			state.blend = MaterialFormat::ParseBlend(args.at("blend").get<std::string>());
		if (args.contains("cull"))
			state.cull = MaterialFormat::ParseCull(args.at("cull").get<std::string>());
		if (args.contains("depthWrite"))
			state.depthWrite = args.at("depthWrite").get<bool>();
		material.SetOverrides(state);
	}

	const ShaderProperty& FindProperty(Material& material, const std::string& name)
	{
		Shader* shader = material.GetShader();
		if (!shader)
			throw Ember::EditorIssue("The material's shader is missing or does not compile. Check it with shaders.");
		const ShaderProperty* property = shader->FindProperty(name);
		if (!property)
			throw Ember::EditorIssue("The shader has no property '" + name + "'. List them with shaders.");
		return *property;
	}

	void Apply(Material& material, const Json& args)
	{
		if (args.contains("shader"))
		{
			const std::string id = EmberMaterials::FindShader(args.at("shader").get<std::string>());
			ResourceShader* asset = ResourceProperties::Instance()->Find<ResourceShader>(id.c_str());
			if (asset && ShaderManager::IsGenerator(*asset))
				throw Ember::EditorIssue("Assign a compute generator to a Render Texture. Choose a graphics shader for the material.");
			material.SetShader(id);
		}
		for (nlohmann::json& name : args.value("reset", Json::array()))
		{
			material.Reset(name.get<std::string>());
		}
		const nlohmann::json properties = args.value("properties", Json::object());
		if (!properties.is_object())
			throw Ember::EditorIssue("properties must be an object of names and values.");
		for (const NlohmannUtilities::Item<const nlohmann::json>& nameEntry : properties.items())
		{
			const std::string& name = nameEntry.key();
			const nlohmann::json& value = nameEntry.value();
			material.Set(name, ReadValue(FindProperty(material, name), value));
		}
		ApplyState(material, args);
	}

	Json Describe(ResourceMaterial& asset, Material& material)
	{
		Shader* shader = material.GetShader();
		Json result = {{"material", asset.GetAssetsFile()}, {"id", asset.GetUUID()}, {"editable", asset.Editable()},
			{"shader", shader ? shader->Name() : material.ShaderId()}, {"properties", Json::array()}};
		if (const std::string problem = material.Problem(); !problem.empty())
			result["error"] = problem;
		if (!shader)
			return result;
		for (const ShaderProperty& property : shader->Properties())
		{
			nlohmann::json entry = DescribeProperty(property);
			entry["value"] = ShaderValues::Write(*material.Get(property.name));
			result["properties"].push_back(entry);
		}
		result["state"] = DescribeState(material.State());
		return result;
	}

	bool IsChange(const Json& args)
	{
		for (const char* key : {"shader", "properties", "reset", "blend", "cull", "depthWrite", "resetState"})
		{
			if (args.contains(key))
				return true;
		}
		return false;
	}
}

std::string EmberMaterials::FindShader(const std::string& name)
{
	for (ShaderManager::Entry& entry : ShaderManager::List())
	{
		ResourceShader* asset = ResourceProperties::Instance()->Find<ResourceShader>(entry.id.c_str());
		if (asset && !AIAccessible(asset->GetAssetsFile()))
		{
			continue;
		}
		if (entry.id == name || entry.name == name)
			return entry.id;
	}
	ResourceShader* asset = FindAsset<ResourceShader>(name, RESOURCE_TYPE::SHADER);
	if (!asset)
		throw Ember::EditorIssue("Unknown shader. List the available shaders with shaders.");
	return asset->GetUUID();
}

ResourceMaterial& EmberMaterials::FindMaterial(const std::string& name)
{
	ResourceMaterial* asset = FindAsset<ResourceMaterial>(name, RESOURCE_TYPE::MATERIAL);
	if (!asset)
		throw Ember::EditorIssue("Unknown material. Look it up with assets.");
	return *asset;
}

Json EmberMaterials::DescribeShader(const Json& args)
{
	if (args.contains("shader"))
	{
		const std::string id = FindShader(args.at("shader").get<std::string>());
		Shader* shader = ShaderManager::Find(id);
		Json result = {{"id", id}, {"properties", Json::array()}};
		// A shader with a new mistake keeps its last working version.
		if (const std::string problem = ShaderManager::Problem(id); !problem.empty())
			result["error"] = problem;
		if (!shader)
			return result;
		result["name"] = shader->Name();
		result["generator"] = shader->IsGenerator();
		result["features"] = shader->Features().List();
		result["state"] = DescribeState(shader->State());
		for (const ShaderProperty& property : shader->Properties())
		{
			result["properties"].push_back(DescribeProperty(property));
		}
		return result;
	}
	Json shaders = Json::array();
	for (ShaderManager::Entry& entry : ShaderManager::List())
	{
		ResourceShader* asset = ResourceProperties::Instance()->Find<ResourceShader>(entry.id.c_str());
		if (asset && !AIAccessible(asset->GetAssetsFile()))
		{
			continue;
		}
		Json row = {{"name", entry.name}, {"id", entry.id}};
		row["generator"] = asset && ShaderManager::IsGenerator(*asset);
		if (asset)
			row["path"] = asset->GetAssetsFile();
		if (const std::string problem = ShaderManager::Problem(entry.id); !problem.empty())
			row["error"] = problem;
		shaders.push_back(row);
	}
	return shaders;
}

Json EmberMaterials::Edit(ResourceMaterial& asset, const Json& args, ComponentMeshRenderer* renderer)
{
	const bool unique = args.value("makeUnique", false);
	if (unique && !renderer)
		throw Ember::EditorIssue("Choose a mesh node to make its material unique.");
	const bool change = IsChange(args);
	const unsigned required = change && !unique ? FolderAccess::AIRead | FolderAccess::AIWrite : FolderAccess::AIRead;
	if (!AIAccessible(asset.GetAssetsFile(), required))
	{
		throw Ember::EditorIssue("This material is not available to Ember.");
	}
	std::shared_ptr<Material> material = asset.Get();
	if (!material)
	{
		throw Ember::EditorIssue("The material cannot be read: " + asset.Problem());
	}
	if (unique)
	{
		// Validate the full edit before creating a file or changing the renderer binding.
		Material next(*material);
		Apply(next, args);
		ResourceMaterial& copy = MaterialEditor::MakeUnique(renderer->Slot(), next, FolderAccess::AIRead | FolderAccess::AIWrite);
		return Describe(copy, next);
	}
	if (!change)
	{
		return Describe(asset, *material);
	}
	if (!asset.Editable())
	{
		throw Ember::EditorIssue("Materials in Packages are read-only. Use material with node and makeUnique:true to edit a copy.");
	}
	Material next(*material);
	Apply(next, args);
	*material = std::move(next);
	asset.Store();
	return Describe(asset, *material);
}

std::string EmberMaterials::Create(const std::string& name, const Json& args)
{
	Material material(name, Material::InitialShader());
	Apply(material, args);
	return material.Save().dump(4);
}
