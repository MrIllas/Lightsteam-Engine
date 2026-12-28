#include "VaultMetadata.h"
#include "AudioTypes.h"
#include "GameConfig.h"
#include "LSUUID.h"
#include "ModuleResources.h"
#include "ResourceMaterial.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"

namespace AssetVault
{
	namespace
	{
		RESOURCE_TYPE Type(const std::string& path)
		{
			auto ext = Ember::Extension(path);
			if (ext.empty()) return RESOURCE_TYPE::UNKNOWN;
			return ModuleResources::GetResourceType(ext.substr(1));
		}

		Json TextureSettings(const Json& data, bool fromProject)
		{
			if (!data.is_object()) throw std::runtime_error("Invalid texture import settings.");
			const auto cutoff = data.value("AlphaCutoff", 0.f);
			if (!std::isfinite(cutoff) || cutoff < 0 || cutoff > 1)
				throw std::runtime_error("Invalid texture alpha cutoff.");
			const bool normal = data.value("NormalMap", false);
			const bool environment = data.value("PrefilterEnvironment", false);
			const bool compressed = data.value("Compressed", false);
			if ((compressed && (normal || environment)) || (normal && environment))
				throw std::runtime_error("Incompatible texture import settings.");

			// Sparse Vault records use fresh-import defaults. Older project sidecars use the resource loader's defaults.
			auto sampler = ResourceTexture::ReadSampler(data);
			const auto sampling = data.value("Sampling", Json::object());
			if (!sampling.is_object()) throw std::runtime_error("Invalid texture sampler.");
			if (!fromProject && !sampling.contains("anisotropic")) sampler.anisotropic = true;
			auto sprites = data.value("Sprites", Json::object());
			if (!sprites.is_object()) throw std::runtime_error("Invalid sprite regions.");
			for (const auto& region : sprites)
			{
				if (!region.is_object()) throw std::runtime_error("Invalid sprite region.");
			}
			return {
				{"NormalMap", normal}, {"PrefilterEnvironment", environment}, {"Compressed", compressed},
				{"AlphaCutoff", cutoff}, {"Linear", data.value("Linear", normal)}, {"Nearest", data.value("Nearest", false)},
				{"Mipmaps", data.value("Mipmaps", !fromProject)}, {"Sprites", std::move(sprites)},
				{"Sampling", {{"wrapU", int(sampler.wrapU)}, {"wrapV", int(sampler.wrapV)},
					{"minFilter", int(sampler.minFilter)}, {"anisotropic", sampler.anisotropic}}}
			};
		}

		Json ClipSettings(const Json& data)
		{
			if (!data.is_object()) throw std::runtime_error("Invalid clip import settings.");
			Json settings = Audio::ClipSettings();
			for (auto& [key, value] : settings.items())
			{
				if (data.contains(key)) value = data.at(key);
			}
			const auto load = settings.at("load").get<std::string>();
			if ((load != "Automatic" && load != "Decompress on Load" && load != "Compressed in Memory" && load != "Streaming") ||
				!settings.at("mono").is_boolean() || settings.at("loopStart").get<double>() < 0 || settings.at("loopEnd").get<double>() < 0)
				throw std::runtime_error("Invalid audio clip settings.");
			return settings;
		}
	}

	Json ReadSidecar(const fs::path& source)
	{
		auto meta = source;
		meta += ".meta";
		if (!fs::is_regular_file(meta)) return {};
		CheckedPath(meta.parent_path(), Ember::Utf8(meta.filename()));
		auto data = Json::parse(GameFiles::Read(meta), nullptr, false);
		if (!data.is_object() || !data.contains("UUID") || !data.contains("Type"))
		{
			if (source.is_absolute()) return {}; // External tools also use the .meta extension.
			throw std::runtime_error("Invalid Library metadata: " + Ember::Utf8(meta));
		}
		return data;
	}

	Paths ResourceIds(const Json& meta)
	{
		Paths result;
		if (meta.contains("UUID")) result.push_back(meta.at("UUID"));
		if (meta.contains("Model Meshes"))
		{
			for (const auto& mesh : meta.at("Model Meshes")) result.push_back(mesh.at("Uuid"));
		}
		return result;
	}

	Json ProjectSettings(const std::string& path, const Json& meta)
	{
		Json result = Json::object();
		if (meta.empty()) return result;
		const auto type = Type(path);
		if (type == RESOURCE_TYPE::TEXTURE) result["textureSettings"] = TextureSettings(meta, true);
		if (type == RESOURCE_TYPE::AUDIO_CLIP) result["audioSettings"] = ClipSettings(meta.value("Audio", Json::object()));
		if (type == RESOURCE_TYPE::MODEL && meta.contains("Imported Materials"))
		{
			for (const auto& [slot, entry] : meta.at("Imported Materials").items())
			{
				if (!entry.is_object() || entry.value("SourceModel", "") != meta.at("UUID").get<std::string>()) continue;
				auto& material = result["modelMaterials"][slot];
				material = entry;
				material.erase("SourceModel");
			}
		}
		return result;
	}

	Json VaultSettings(const std::string& path, const Json& record)
	{
		Json result = Json::object();
		const auto type = Type(path);
		if (type == RESOURCE_TYPE::TEXTURE && record.contains("textureSettings"))
			result["textureSettings"] = TextureSettings(record.at("textureSettings"), false);
		if (type == RESOURCE_TYPE::AUDIO_CLIP && record.contains("audioSettings"))
			result["audioSettings"] = ClipSettings(record.at("audioSettings"));
		if (type == RESOURCE_TYPE::MODEL && record.contains("modelMaterials"))
			result["modelMaterials"] = record.at("modelMaterials");
		return result;
	}

	void SaveSettings(Json& record, const Json& settings)
	{
		for (auto key : {"textureSettings", "audioSettings", "modelMaterials"})
		{
			if (settings.contains(key)) record[key] = settings.at(key);
			else record.erase(key);
		}
	}

	Json NewMetadata(const std::string& target, const Json& settings, const IdMap& ids)
	{
		const auto type = Type(target);
		if (settings.empty() && type != RESOURCE_TYPE::MATERIAL) return {};
		const auto id = LS_UUID::Generate();
		Json meta = {{"Asset Filepath", target}, {"Project Filepath", ""}, {"UUID", id},
			{"Name", ""}, {"Version", ""}, {"Type", int(type)}};
		if (settings.contains("textureSettings")) meta.update(settings.at("textureSettings"));
		if (settings.contains("audioSettings")) meta["Audio"] = settings.at("audioSettings");
		if (settings.contains("modelMaterials"))
		{
			meta["Model Meshes"] = Json::array();
			for (const auto& [slot, original] : settings.at("modelMaterials").items())
			{
				auto material = original;
				const auto found = ids.find(material.at("UUID").get<std::string>());
				if (found == ids.end() || !ResourceProperties::Instance()->Find<ResourceMaterial>(found->second.c_str()))
					throw std::runtime_error("Missing mapped material for " + target);
				material["UUID"] = found->second;
				material["SourceModel"] = id;
				for (auto& value : material.at("Properties"))
				{
					if (!value.is_string()) continue;
					auto texture = ids.find(value.get<std::string>());
					if (texture != ids.end()) value = texture->second;
				}
				meta["Imported Materials"][slot] = std::move(material);
			}
		}
		return meta;
	}

	// Restoring the last saved settings can leave history with no file diff, even when the resident image changed.
	void ReplaceSettings(const std::string& id, const Json& settings)
	{
		auto* pool = ResourceProperties::Instance();
		if (settings.contains("textureSettings"))
		{
			auto* texture = pool->Find<ResourceTexture>(id.c_str());
			if (!texture) throw std::runtime_error("Refresh Library before replacing this texture.");
			nlohmann::JsonData data;
			data.data = settings.at("textureSettings");
			texture->LoadUnique(data);
			const auto revision = texture->pixelRevision;
			TextureImporter::ImportToProject(texture);
			if (texture->pixelRevision == revision) throw std::runtime_error("Could not regenerate texture data.");
			texture->Save();
		}
		if (settings.contains("audioSettings"))
		{
			auto* clip = pool->Find<ResourceAudioClip>(id.c_str());
			if (!clip) throw std::runtime_error("Refresh Library before replacing this clip.");
			clip->settings.update(nlohmann::ordered_json(settings.at("audioSettings")));
			clip->Save();
		}
	}
}
