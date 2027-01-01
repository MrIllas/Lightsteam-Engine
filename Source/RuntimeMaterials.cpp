#include "RuntimeMaterials.h"
#include "RenderProfile.h"
#include "CameraAsset.h"
#include "ComponentMeshRenderer.h"
#include "LSUUID.h"
#include "Material.h"
#include "ModuleResources.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "ShaderGlobals.h"
#include "ShaderManager.h"

#include <map>
#include <stdexcept>

namespace
{
	using Scripts::Json;

	// Script materials and every asset that a script touched stay loaded until Play ends.
	std::map<std::string, std::shared_ptr<Material>> kept;
	// Private copies belong to their renderer.
	std::map<std::string, std::weak_ptr<Material>> copies;

	std::shared_ptr<Material> FindMaterial(const std::string& id)
	{
		if (std::map<std::string, std::shared_ptr<Material>>::iterator it = kept.find(id); it != kept.end())
			return it->second;
		if (std::map<std::string, std::weak_ptr<Material>>::iterator it = copies.find(id); it != copies.end())
		{
			if (std::shared_ptr<Material> copy = it->second.lock())
				return copy;
			copies.erase(it);
		}
		ResourceMaterial* asset = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
		std::shared_ptr<Material> material = asset ? asset->Get() : nullptr;
		if (!material)
			throw std::runtime_error("The material does not exist anymore.");
		kept[id] = material;
		return material;
	}

	std::string Keep(std::shared_ptr<Material> material)
	{
		material->uuid = LS_UUID::Generate();
		const std::string id = material->uuid;
		kept[id] = std::move(material);
		return id;
	}

	// Scripts name the kind of a value because JSON has fewer types than shaders.
	ShaderValue ReadValue(const std::string& kind, const Json& value)
	{
		if (kind == "float")
			return value.get<float>();
		if (kind == "int")
			return value.get<int>();
		if (kind == "texture")
			return TextureReference{value.get<std::string>()};
		ShaderValue result = ShaderValues::Read(value);
		const bool matches = kind == "matrix" ? std::holds_alternative<float4x4>(result) : std::holds_alternative<float4>(result);
		if (!matches)
			throw std::runtime_error("Invalid shader value.");
		return result;
	}

	// A color outside the Properties block has no type to mark it, so it is stored in linear light.
	ShaderValue ReadColor(const Json& value)
	{
		return ShaderValues::ToLinear(std::get<float4>(ReadValue("color", value)));
	}

	Json WriteValue(const std::string& name, const std::string& kind, const std::optional<ShaderValue>& value, bool linearColor)
	{
		if (!value)
		{
			if (kind == "float")
				return 0.f;
			if (kind == "int")
				return 0;
			if (kind == "texture")
				return "";
			return ShaderValues::Write(kind == "matrix" ? ShaderValue(float4x4::identity) : ShaderValue(float4::zero));
		}
		const float* number = std::get_if<float>(&*value);
		const int* integer = std::get_if<int>(&*value);
		if (kind == "float" && integer)
			return float(*integer);
		if (kind == "int" && number)
			return int(*number);
		const bool matches = kind == "float" || kind == "int" ? number || integer
			: kind == "texture"								  ? std::holds_alternative<TextureReference>(*value)
			: kind == "matrix"								  ? std::holds_alternative<float4x4>(*value)
															  : std::holds_alternative<float4>(*value);
		if (!matches)
			throw std::runtime_error("Shader property '" + name + "' has another type.");
		if (kind == "color" && linearColor)
			return ShaderValues::Write(ShaderValues::ToGamma(std::get<float4>(*value)));
		return ShaderValues::Write(*value);
	}

	template<class Renderer> Json ProcessSlot(Renderer& renderer, const std::string& key, const Json& value)
	{
		if (!value.is_null())
		{
			const std::string id = value.get<std::string>();
			const bool asset = id.empty() || ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
			if (asset)
				renderer.AssignMaterial(id);
			else
				renderer.SetMaterial(FindMaterial(id));
			return true;
		}
		std::shared_ptr<Material> material = key == "own" ? renderer.GetMaterial() : renderer.GetSharedMaterial();
		if (!material)
			return "";
		// Instantiate gives a private copy a new ID. SharedMaterial can be the
		// first script access to it, before the owning component's Material getter.
		if (!kept.contains(material->uuid) && !ResourceProperties::Instance()->Find<ResourceMaterial>(material->uuid.c_str()))
			copies[material->uuid] = material;
		return material->uuid;
	}

	void RequireProperty(const Material& material, const std::string& name)
	{
		Shader* shader = material.GetShader();
		if (shader && !shader->Uses(name))
			throw std::runtime_error("Shader '" + shader->Name() + "' has no property '" + name + "'.");
	}

	bool IsLinearColor(const Material& material, const std::string& name)
	{
		Shader* shader = material.GetShader();
		const ShaderProperty* property = shader ? shader->FindProperty(name) : nullptr;
		return !property || property->type != PropertyType::Color;
	}

	Json Describe(const std::string& id)
	{
		Shader* shader = ShaderManager::Find(id);
		if (!shader)
			throw std::runtime_error(ShaderManager::Problem(id));
		nlohmann::ordered_json properties = Json::array();
		for (const ShaderProperty& property : shader->Properties())
		{
			properties.push_back({{"Name", property.name}, {"Label", property.label}, {"Type", ShaderValues::TypeName(property.type)},
				{"Minimum", property.minimum}, {"Maximum", property.maximum}, {"Semantic", property.semantic}});
		}
		return {{"name", shader->Name()}, {"properties", properties}, {"features", shader->Features().List()}};
	}

	Json ProcessState(Material& material, const std::string& key, const Json& value)
	{
		if (!value.is_null())
		{
			MaterialState next = material.Overrides();
			if (key == "blend")
				next.blend = MaterialFormat::ParseBlend(value.get<std::string>());
			else if (key == "cull")
				next.cull = MaterialFormat::ParseCull(value.get<std::string>());
			else if (key == "depthWrite")
				next.depthWrite = value.get<bool>();
			else if (key == "reset")
				next = {};
			else
				throw std::runtime_error("Unknown render state.");
			material.SetOverrides(next);
			return true;
		}
		const Graphics::RenderState state = material.State();
		if (key == "blend")
			return MaterialFormat::BlendName(state.blend);
		if (key == "cull")
			return MaterialFormat::CullName(state.cull);
		return state.depthWrite;
	}

	Json ProcessMaterial(const std::string& op, const std::string& id, const std::string& key, const Json& value)
	{
		std::shared_ptr<Material> material = FindMaterial(id);
		const bool write = !value.is_null();
		if (op == "materialName")
		{
			if (write)
				material->name = value.get<std::string>();
			return material->name;
		}
		if (op == "materialShader")
		{
			if (write)
				material->SetShader(value.get<std::string>());
			return material->ShaderId();
		}
		if (op == "materialHas")
			return material->Has(key);
		if (op == "materialReset")
		{
			material->Reset(key);
			return true;
		}
		if (op == "materialState")
			return ProcessState(*material, key, value);
		if (op == "materialSemantic")
		{
			const ShaderProperty* property = material->FindSemantic(key);
			if (!property)
				throw std::runtime_error("Shader does not declare the material role '" + key + "'.");
			const char* const kind = key == "color" ? "color" : "texture";
			if (!write)
				return WriteValue(property->name, kind, material->Get(property->name), false);
			material->Set(property->name, ReadValue(kind, value));
			return true;
		}
		if (op == "materialSet")
		{
			RequireProperty(*material, key);
			const std::string kind = value.at("kind").get<std::string>();
			const bool linear = kind == "color" && IsLinearColor(*material, key);
			material->Set(key, linear ? ReadColor(value.at("value")) : ReadValue(kind, value.at("value")));
			return true;
		}
		if (op != "materialGet")
			throw std::runtime_error("Unknown material operation.");
		const size_t split = key.find(':');
		const std::string kind = key.substr(0, split), name = key.substr(split + 1);
		RequireProperty(*material, name);
		return WriteValue(name, kind, material->Get(name), IsLinearColor(*material, name));
	}
}

bool RuntimeMaterials::Process(const std::string& op, const std::string& id, const std::string& key, const Json& value, Json& result)
{
	if (op == "renderTexture" || op == "skybox")
	{
		RESOURCE_TYPE kind = op == "skybox" ? RESOURCE_TYPE::SKYBOX : RESOURCE_TYPE::RENDER_TEXTURE;
		CameraAsset* target = CameraAsset::Find(id, kind);
		if (!target)
			throw std::runtime_error("Invalid camera asset");
		result = target->RuntimeSetting(key, value);
	}
	else if (op == "shaderFind")
		result = ShaderManager::FindId(key);
	else if (op == "shaderInfo")
		result = Describe(id);
	else if (op == "globalSet")
	{
		const std::string kind = value.at("kind").get<std::string>();
		ShaderGlobals::Set(key, kind == "color" ? ReadColor(value.at("value")) : ReadValue(kind, value.at("value")));
		result = true;
	}
	else if (op == "globalGet")
	{
		const size_t split = key.find(':');
		const std::string name = key.substr(split + 1);
		result = WriteValue(name, key.substr(0, split), ShaderGlobals::Get(name), true);
	}
	else if (op == "materialCreate")
	{
		const std::string shader = value.at("shader").get<std::string>();
		if (shader.empty())
			result = Keep(std::make_shared<Material>(*FindMaterial(value.at("source").get<std::string>())));
		else
			result = Keep(std::make_shared<Material>("Material", shader));
	}
	else if (op == "materialDestroy")
	{
		if (ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str()))
			throw std::runtime_error("Scripts cannot destroy a material asset.");
		kept.erase(id);
		copies.erase(id);
		result = true;
	}
	else if (op.starts_with("material") && op.size() > 8)
		result = ProcessMaterial(op, id, key, value);
	else
		return false;
	return true;
}

Scripts::Json RuntimeMaterials::ProcessRenderer(ComponentMeshRenderer& renderer, const std::string& key, const Json& value)
{
	if (key == "lods")
	{
		if (value.is_null())
			return renderer.Lods();
		for (const nlohmann::ordered_json& level : value)
		{
			std::string id = level.at("mesh").get<std::string>();
			if (!ResourceProperties::Instance()->Find<ResourceMesh>(id.c_str()))
				throw std::runtime_error("Missing LOD mesh " + id);
		}
		renderer.SetLods(value);
		return true;
	}
	if (key == "clearOverrides")
	{
		if (value.is_null())
			throw std::runtime_error("Specify an override name or an empty string.");
		const std::string name = value.get<std::string>();
		if (name.empty())
			renderer.properties = {};
		else
		{
			renderer.GetSharedMaterial();
			renderer.properties.Clear(name);
		}
		return true;
	}
	if (key.starts_with("override:"))
	{
		const size_t delimiter = key.find(':', 9);
		if (delimiter == std::string::npos)
			throw std::runtime_error("Invalid renderer property.");
		const std::string kind = key.substr(9, delimiter - 9);
		const std::string name = key.substr(delimiter + 1);
		std::shared_ptr<Material> material = renderer.GetSharedMaterial();
		if (!material)
			throw std::runtime_error("Assign a material before using renderer overrides.");
		RequireProperty(*material, name);
		bool linear = kind == "color" && IsLinearColor(*material, name);
		if (!value.is_null())
		{
			ShaderValue next = linear ? ReadColor(value) : ReadValue(kind, value);
			material->ValidateValue(name, next);
			Shader* shader = material->GetShader();
			const ShaderProperty* property = shader ? shader->FindProperty(name) : nullptr;
			renderer.properties.Set(name, next, property ? property->semantic : "");
			return true;
		}
		std::map<std::string, ShaderValue>::iterator found = renderer.properties.values.find(name);
		if (found != renderer.properties.values.end())
			return WriteValue(name, kind, found->second, linear);
		std::optional<ShaderValue> fallback = material->Get(name);
		if (!fallback)
			fallback = ShaderGlobals::Get(name);
		return WriteValue(name, kind, fallback, linear);
	}
	constexpr std::string_view options[] = {"ink", "sortingLayer", "sortingOrder", "castShadows", "receiveShadows"};
	const bool polyx = key.starts_with("polyx");
	if (polyx || std::ranges::contains(options, key))
	{
		if (polyx && ProjectGraphicsPipeline() != GraphicsPipeline::Polyx)
		{
			if (!value.is_null())
				return true;
			if (key == "polyxSnap")
				return int(PolyxMeshSettings::Snap::Off);
			if (key == "polyxReveal")
				return int(PolyxMeshSettings::Reveal::Off);
			if (key == "polyxYaw")
				return 0.f;
			return false;
		}
		Json settings = {{"ink", renderer.ink}, {"sortingLayer", renderer.sortingLayer}, {"sortingOrder", renderer.sortingOrder},
			{"castShadows", renderer.castShadows}, {"receiveShadows", renderer.receiveShadows}};
#if LIGHTSTEAM_HAS_POLYX
		renderer.polyx.Save(settings);
#endif
		if (value.is_null())
			return settings.at(key);
		settings.at(key) = value;
		renderer.SetRenderOptions(settings);
		return true;
	}
	return ProcessSlot(renderer, key, value);
}

Scripts::Json RuntimeMaterials::ProcessParticle(MaterialSlot& slot, const std::string& key, const Json& value)
{
	return ProcessSlot(slot, key, value);
}

void RuntimeMaterials::Reset()
{
	for (CameraAsset* target : ResourceProperties::Instance()->GetResourcePool<CameraAsset>(RESOURCE_TYPE::RENDER_TEXTURE))
		target->ResetOverrides();
	for (CameraAsset* light : ResourceProperties::Instance()->GetResourcePool<CameraAsset>(RESOURCE_TYPE::LIGHTING))
		light->ResetOverrides();
	for (CameraAsset* sky : ResourceProperties::Instance()->GetResourcePool<CameraAsset>(RESOURCE_TYPE::SKYBOX))
		sky->ResetOverrides();
	for (CameraAsset* profile : ResourceProperties::Instance()->GetResourcePool<CameraAsset>(RESOURCE_TYPE::RENDER_PROFILE))
		profile->ResetOverrides();
	for (ResourceMaterial* asset : ResourceProperties::Instance()->GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL))
	{
		asset->Reload();
	}
	kept.clear();
	copies.clear();
	ShaderGlobals::Clear();
}
