#include "PostProfile.h"
#include "CameraAsset.h"
#include "GameObject.h"
#include "Globals.h"
#include "PlayerAPI.h"
#include "Renderer.h"
#include "SceneFormat.h"

#include <algorithm>
#include <format>

using Json = PostProfile::Json;

static Json ValidateEffect(const PostEffect& effect, const Json& values)
{
	if (!values.is_object())
		throw std::runtime_error(std::format("{} needs its settings", effect.name));
	Json result = PostProfile::Start(effect);
	for (Json::const_iterator field = values.begin(); field != values.end(); ++field)
	{
		if (!result.contains(field.key()))
			throw std::runtime_error(std::format("{} has no setting {}", effect.name, field.key()));
		result[field.key()] = *field;
	}
	if (!result.at("enabled").is_boolean())
		throw std::runtime_error(std::format("{} must be on or off", effect.name));
	PostSettings checked;
	for (const PostField& field : effect.fields)
	{
		field.Load(checked, result.at(field.key));
		// Store 1 as 1.0 where scripts expect a fraction.
		result[field.key] = field.Save(checked);
	}
	return result;
}

static Json ValidateMaterials(const Json& values)
{
	if (!values.is_array() || values.size() > PostProfile::maximumMaterials)
		throw std::runtime_error(std::format("Post-processing supports up to {} full-screen materials", PostProfile::maximumMaterials));
	Json result = Json::array();
	std::set<std::string> used;
	for (const Json& entry : values)
	{
		if (!entry.is_object())
			throw std::runtime_error("Expected a full-screen material and its settings");
		Json material = {{"material", ""}, {"enabled", true}, {"afterGrading", false}};
		for (Json::const_iterator field = entry.begin(); field != entry.end(); ++field)
		{
			if (!material.contains(field.key()) || material.at(field.key()).type() != field->type())
				throw std::runtime_error("Invalid setting of a full-screen material: " + field.key());
			material[field.key()] = *field;
		}
		const std::string id = material.at("material").get<std::string>();
		if (id.empty())
			throw std::runtime_error("Choose a full-screen material");
		if (!used.insert(id).second)
			throw std::runtime_error("This material is already in the list. Duplicate the material first.");
		result.push_back(std::move(material));
	}
	// Keep the drawing order in the file.
	std::stable_partition(result.begin(), result.end(), [](const Json& entry)
	{
		return !entry.at("afterGrading").get<bool>();
	});
	return result;
}

Json PostProfile::Validate(const Json& values)
{
	if (!values.is_object())
		throw std::runtime_error("Expected post-processing settings");
	Json result = {{"version", 2}, {"effects", Json::object()}, {"materials", Json::array()}};
	for (Json::const_iterator field = values.begin(); field != values.end(); ++field)
	{
		const std::string& key = field.key();
		const Json& value = *field;
		if (key == "version")
		{
			if (value != result.at("version"))
				throw std::runtime_error("Unsupported post-processing version. Create the asset again.");
		}
		else if (key == "materials")
			result[key] = ValidateMaterials(value);
		else if (key == "effects")
		{
			if (!value.is_object())
				throw std::runtime_error("Expected the effects by name");
			for (Json::const_iterator entry = value.begin(); entry != value.end(); ++entry)
			{
				if (!PostEffects::Find(entry.key()))
					throw std::runtime_error("Unknown post-processing effect " + entry.key());
			}
			// Keep the drawing order in the file.
			for (const PostEffect& effect : PostEffects::All())
				if (value.contains(effect.name))
					result[key][effect.name] = ValidateEffect(effect, value.at(effect.name));
		}
		else
			throw std::runtime_error("Unknown post-processing setting " + key);
	}
	return result;
}

Json PostProfile::Start(const PostEffect& effect)
{
	PostSettings settings;
	effect.start(settings);
	Json result = {{"enabled", true}};
	for (const PostField& field : effect.fields)
		result[field.key] = field.Save(settings);
	return result;
}

Json PostProfile::List(const Json& values)
{
	Json result = Json::array();
	Json last = Json::array();
	for (const Json& entry : values.at("materials"))
	{
		if (entry.at("afterGrading").get<bool>())
			last.push_back(entry.at("material"));
		else
			result.push_back(entry.at("material"));
	}
	const Json& effects = values.at("effects");
	for (Json::const_iterator entry = effects.begin(); entry != effects.end(); ++entry)
		result.push_back(entry.key());
	result.insert(result.end(), last.begin(), last.end());
	return result;
}

PostProfile::PostProfile(const Json& values)
{
	const Json& effects = values.at("effects");
	for (Json::const_iterator entry = effects.begin(); entry != effects.end(); ++entry)
	{
		const Json& fields = *entry;
		if (!fields.at("enabled").get<bool>())
			continue;
		const PostEffect* effect = PostEffects::Find(entry.key());
		for (const PostField& field : effect->fields)
			field.Load(authored, fields.at(field.key));
		enabled.push_back(effect);
	}
	for (const Json& entry : values.at("materials"))
	{
		if (!entry.at("enabled").get<bool>())
			continue;
		std::vector<std::string>& stage = entry.at("afterGrading").get<bool>() ? finalMaterials : materials;
		stage.push_back(entry.at("material").get<std::string>());
	}
	Resolve({});
}

void PostProfile::Resolve(const std::set<std::string>& hidden)
{
	settings = {};
	for (const PostEffect* effect : enabled)
	{
		if (hidden.contains(effect->name))
			continue;
		effect->start(settings);
		for (const PostField& field : effect->fields)
			field.Copy(authored, settings);
	}
}

PostProfile PostProfile::Without(const std::set<std::string>& hidden) const
{
	PostProfile result = *this;
	result.Resolve(hidden);
	for (std::vector<std::string>* stage : {&result.materials, &result.finalMaterials})
		std::erase_if(*stage, [&hidden](const std::string& id)
		{
			return hidden.contains(id);
		});
	return result;
}

bool PostProfile::Active() const
{
	return settings.Enabled() || !materials.empty() || !finalMaterials.empty();
}

std::string PostProfile::CreateAsset(const std::filesystem::path& project, const std::string& scenePath, const Json& values)
{
	return SceneFormat::CreateAsset(project, scenePath, ".renderprofile", RESOURCE_TYPE::RENDER_PROFILE, Validate(values));
}

CameraAsset* PostProfile::Find(const GameObject& root)
{
	return Find(root.postProcessing);
}

CameraAsset* PostProfile::Find(const std::string& sceneProfile)
{
	const std::string& id = sceneProfile.empty() ? PlayerAPI::GetSettings().graphics.Active().postProcessing : sceneProfile;
	return id.empty() ? nullptr : CameraAsset::Find(id, RESOURCE_TYPE::RENDER_PROFILE);
}

void PostProfile::Collect(const GameObject& root, RenderScene& scene)
{
	CameraAsset* asset = Find(root);
	if (!asset || !asset->problem.empty() || asset->GetProjectFile().empty())
		return;
	try
	{
		scene.effects = asset->Effects();
	}
	catch (const std::exception& e)
	{
		asset->problem = e.what();
		LOG(LOG_TYPE::ERRO, "Invalid post-processing. %s", e.what());
	}
}
