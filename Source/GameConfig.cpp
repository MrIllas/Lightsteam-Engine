#include "AudioTypes.h"
#include "GameConfig.h"
#include "Graphics.h"
#include <set>
#include "ProjectManager.h"
#include "LSUUID.h"
#include <fstream>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <memory>
#include <SDL3/SDL.h>

namespace fs = std::filesystem;

const char* GraphicsPipelineName(GraphicsPipeline pipeline)
{
	switch (pipeline)
	{
		case GraphicsPipeline::Rasterized:
			return "Rasterized";
		case GraphicsPipeline::RayTracing:
			return "Ray-tracing";
		case GraphicsPipeline::Polyx:
			return "Polyx";
	}
	throw std::runtime_error("Invalid graphics pipeline.");
}

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(
	RayQuality, rayShadows, rayReflections, rayGI, rayHalfResolution, raySamples, rayDistance, raySunAngle)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(PolyxQuality, pixelRows, pixelColumns, pixelFit, probeResolution, probeSpacing)

namespace
{
	GraphicsPipeline ReadPipeline(const std::string& name)
	{
		for (GraphicsPipeline pipeline : {GraphicsPipeline::Rasterized, GraphicsPipeline::RayTracing, GraphicsPipeline::Polyx})
		{
			if (name == GraphicsPipelineName(pipeline))
				return pipeline;
		}
		throw std::runtime_error("Unknown graphics pipeline: " + name);
	}

	template<class Json> void ReadGraphics(const Json& value, GraphicsSettings& settings)
	{
		const GraphicsPipeline pipeline = ReadPipeline(value.at("pipeline"));
#if defined(LIGHTSTEAM_PLAYER_PIPELINE)
		if (pipeline != GraphicsPipeline::LIGHTSTEAM_PLAYER_PIPELINE)
			throw std::runtime_error("The game package and player use different rendering pipelines. Rebuild the game.");
#endif
		const Json& profiles = value.at("profiles");
		if (!profiles.is_array())
			throw std::runtime_error("Expected a list of graphics profiles.");
		GraphicsSettings loaded;
		loaded.profiles.clear();
		loaded.pipeline = pipeline;
		for (const Json& entry : profiles)
		{
			GraphicsProfile& profile = loaded.profiles.emplace_back();
			entry.at("id").get_to(profile.id);
			entry.at("name").get_to(profile.name);
			profile.pipeline = ReadPipeline(entry.at("pipeline"));
			entry.at("startup").get_to(profile.startup);
			profile.includeInBuild = entry.value("includeInBuild", false);
			profile.postProcessing = entry.value("postProcessing", "");
			profile.giBudget = entry.value("giBudget", profile.giBudget);
			profile.volumeSteps = entry.value("volumeSteps", profile.volumeSteps);
#if LIGHTSTEAM_HAS_POLYX
			if (profile.pipeline == GraphicsPipeline::Polyx)
			{
				entry.at("polyx").get_to(profile.polyx);
			}
			else
#endif
			{
				entry.at("quality").get_to(profile.quality);
#if LIGHTSTEAM_HAS_RAYS
				if (profile.pipeline == GraphicsPipeline::RayTracing)
					entry.at("rays").get_to(profile.rays);
#endif
			}
		}
		loaded.Validate();
		loaded.SetPipeline(pipeline);
		settings = std::move(loaded);
	}

	template<class Json> void WriteGraphics(Json& value, const GraphicsSettings& settings)
	{
		value = {{"pipeline", GraphicsPipelineName(settings.pipeline)}, {"profiles", Json::array()}};
		for (const GraphicsProfile& profile : settings.profiles)
		{
			Json entry = {{"id", profile.id}, {"name", profile.name}, {"pipeline", GraphicsPipelineName(profile.pipeline)},
				{"startup", profile.startup}, {"includeInBuild", profile.includeInBuild}, {"postProcessing", profile.postProcessing},
				{"giBudget", profile.giBudget}, {"volumeSteps", profile.volumeSteps}};
#if LIGHTSTEAM_HAS_POLYX
			if (profile.pipeline == GraphicsPipeline::Polyx)
			{
				entry["polyx"] = profile.polyx;
			}
			else
#endif
			{
				entry["quality"] = profile.quality;
#if LIGHTSTEAM_HAS_RAYS
				if (profile.pipeline == GraphicsPipeline::RayTracing)
					entry["rays"] = profile.rays;
#endif
			}
			value["profiles"].push_back(std::move(entry));
		}
	}
}

void from_json(const nlohmann::json& value, GraphicsSettings& settings)
{
	ReadGraphics(value, settings);
}

void from_json(const nlohmann::ordered_json& value, GraphicsSettings& settings)
{
	ReadGraphics(value, settings);
}

void to_json(nlohmann::json& value, const GraphicsSettings& settings)
{
	WriteGraphics(value, settings);
}

void to_json(nlohmann::ordered_json& value, const GraphicsSettings& settings)
{
	WriteGraphics(value, settings);
}

GraphicsSettings::GraphicsSettings(GraphicsPipeline initial)
{
	SetPipeline(initial);
}

void GraphicsSettings::SetPipeline(GraphicsPipeline next)
{
	pipeline = next;
	for (size_t i = 0; i < profiles.size(); ++i)
	{
		if (profiles[i].pipeline == pipeline && profiles[i].startup)
		{
			selected = i;
			return;
		}
	}
	selected = profiles.size();
	GraphicsProfile& profile = profiles.emplace_back();
	profile.pipeline = pipeline;
	profile.id = std::string("default-") + GraphicsPipelineName(pipeline);
}

const GraphicsProfile& GraphicsSettings::Active() const
{
	return profiles.at(selected);
}

GraphicsProfile& GraphicsSettings::Active()
{
	return profiles.at(selected);
}

bool GraphicsSettings::Select(const std::string& id)
{
	for (size_t i = 0; i < profiles.size(); ++i)
	{
		if (profiles[i].pipeline == pipeline && profiles[i].id == id)
		{
			selected = i;
			return true;
		}
	}
	return false;
}

void GraphicsSettings::SetDefault(const std::string& id)
{
	if (!Select(id))
		throw std::runtime_error("Choose a profile from this pipeline.");
	for (GraphicsProfile& profile : profiles)
	{
		if (profile.pipeline == pipeline)
			profile.startup = profile.id == id;
	}
}

void GraphicsSettings::Create(const std::string& name, bool duplicate)
{
	GraphicsProfile profile = duplicate ? Active() : GraphicsProfile{};
	profile.pipeline = pipeline;
	profile.id = LS_UUID::Generate();
	profile.startup = false;
	profile.includeInBuild = false;
	profile.name = name;
	profiles.push_back(std::move(profile));
	selected = profiles.size() - 1;
}

void GraphicsSettings::Remove(const std::string& id)
{
	auto match = [this](const GraphicsProfile& profile)
	{
		return profile.pipeline == pipeline;
	};
	std::vector<GraphicsProfile>::iterator it = std::find_if(profiles.begin(), profiles.end(), [&](const GraphicsProfile& profile)
	{
		return match(profile) && profile.id == id;
	});
	if (it == profiles.end())
		return;
	if (std::count_if(profiles.begin(), profiles.end(), match) == 1)
		throw std::runtime_error("Keep at least one graphics profile.");
	const std::string current = Active().id;
	const bool startup = it->startup;
	profiles.erase(it);
	if (startup)
		std::find_if(profiles.begin(), profiles.end(), match)->startup = true;
	if (!Select(current))
		SetPipeline(pipeline);
}

void GraphicsSettings::Validate(bool packaged) const
{
	std::set<std::string> ids;
	std::set<std::pair<GraphicsPipeline, std::string>> names;
	std::set<GraphicsPipeline> pipelines, defaults;
	pipelines.insert(pipeline);
	for (const GraphicsProfile& profile : profiles)
	{
		GraphicsPipelineName(profile.pipeline);
		if (packaged && (profile.pipeline != pipeline || (!profile.startup && !profile.includeInBuild)))
			throw std::runtime_error("Unexpected graphics profile in game package.");
		pipelines.insert(profile.pipeline);
		if (profile.startup && !defaults.insert(profile.pipeline).second)
			throw std::runtime_error("Choose one default profile per pipeline.");
		if (profile.id.empty() || !ids.insert(profile.id).second)
			throw std::runtime_error("Missing or duplicate graphics profile ID.");
		if (profile.name.find_first_not_of(" \t\r\n") == std::string::npos || !names.emplace(profile.pipeline, profile.name).second)
			throw std::runtime_error("Use a unique, non-empty graphics profile name within each pipeline.");
		if (profile.giBudget < 1 || profile.giBudget > Graphics::irradianceCapacity || profile.volumeSteps < 4 || profile.volumeSteps > 64)
			throw std::runtime_error("Invalid graphics profile lighting budget.");
#if LIGHTSTEAM_HAS_POLYX
		if (profile.pipeline == GraphicsPipeline::Polyx)
		{
			profile.polyx.Validate();
			continue;
		}
#endif
		profile.quality.Validate();
#if LIGHTSTEAM_HAS_RAYS
		if (profile.pipeline == GraphicsPipeline::RayTracing)
			profile.rays.Validate();
#endif
	}
	if (defaults != pipelines)
		throw std::runtime_error("Each pipeline needs a default graphics profile.");
}

void GraphicsSettings::PrepareBuild()
{
	Validate();
	std::erase_if(profiles, [this](const GraphicsProfile& profile)
	{
		return profile.pipeline != pipeline || (!profile.startup && !profile.includeInBuild);
	});
	SetPipeline(pipeline);
}

bool GameConfig::ValidProductName(const std::string& product)
{
	std::string device = product.substr(0, product.find('.'));
	for (char& ch : device)
	{
		ch = char(std::toupper(static_cast<unsigned char>(ch)));
	}
	const bool reserved = device == "NUL" || device == "AUX" || device == "CON" || device == "PRN" ||
		(device.size() == 4 && (device.starts_with("COM") || device.starts_with("LPT")) && device.back() >= '1' && device.back() <= '9');
	return !reserved && !product.empty() && product.size() <= 120 && product.find_first_of("\\/:*?\"<>|") == std::string::npos &&
		product.back() != '.' && product.back() != ' ' &&
		std::none_of(product.begin(), product.end(), [](unsigned char ch)
	{
		return ch < 32;
	});
}

void GameConfig::ValidateLayers() const
{
	const std::array<std::string, 32> defaults = GameConfig{}.layers;
	for (size_t i = 0; i < layers.size(); ++i)
	{
		if (!defaults[i].empty() && layers[i] != defaults[i])
		{
			throw std::runtime_error("Reserved layer " + std::to_string(i) + " must be named " + defaults[i]);
		}
		if (!layers[i].empty() && std::count(layers.begin(), layers.end(), layers[i]) != 1)
		{
			throw std::runtime_error("Duplicate layer name: " + layers[i]);
		}
	}
}

void GameConfig::ValidatePhysics() const
{
	for (float axis : gravity)
	{
		if (!std::isfinite(axis) || std::abs(axis) > 1e6f)
			throw std::runtime_error("Gravity must be a finite acceleration.");
	}
	for (const std::array<int, 2>& layers : ignoredCollisions)
	{
		if (layers[0] < 0 || layers[0] > 31 || layers[1] < 0 || layers[1] > 31)
			throw std::runtime_error("Ignored collisions must use layer indices from 0 to 31.");
	}
}

void GameConfig::Validate() const
{
	graphics.Validate();
	nlohmann::ordered_json mixer = Audio::DefaultMixer();
	mixer.update(audio);
	Audio::ValidateMixer(mixer);
	ValidateLayers();
	ValidatePhysics();
	if ((uiBackend != "CPU" && uiBackend != "GPU") || !std::isfinite(uiScale) || uiScale <= 0 || uiScale > 100)
		throw std::runtime_error("Choose a valid UI backend and scale.");
	if (!ValidProductName(product))
	{
		throw std::runtime_error("Choose a valid Windows filename for Product Name.");
	}
	if (width < 320 || width > 16384 || height < 180 || height > 16384)
	{
		throw std::runtime_error("Resolution must be between 320 x 180 and 16384 x 16384.");
	}
	if (mode != "Windowed" && mode != "Borderless" && mode != "Fullscreen")
	{
		throw std::runtime_error("Unknown window mode.");
	}
	if (scenes.empty())
		throw std::runtime_error("Add at least one saved scene to Build Settings.");
}

std::string GameFiles::Read(const fs::path& path)
{
	std::ifstream in(path, std::ios::binary | std::ios::ate);
	std::fpos<_Mbstatet> size = in.tellg();
	if (size < 0 || size > 0x7fffffff)
		throw std::runtime_error("Missing or oversized file: " + path.string());
	std::string data(size_t(size), '\0');
	if (!in.seekg(0).read(data.data(), data.size()))
		throw std::runtime_error("Cannot read " + path.string());
	return data;
}

void GameFiles::Write(const fs::path& path, const std::string& data)
{
	if (path.has_parent_path())
		fs::create_directories(path.parent_path());
	std::ofstream out(path, std::ios::binary);
	out.write(data.data(), data.size());
	out.close();
	if (!out)
		throw std::runtime_error("Cannot write " + path.string());
}

void GameFiles::Replace(const fs::path& path, const std::string& data)
{
	std::filesystem::path temp = path;
	temp += "." + LS_UUID::Generate() + ".tmp";
	try
	{
		Write(temp, data);
		fs::rename(temp, path);
	}
	catch (...)
	{
		std::error_code ec;
		fs::remove(temp, ec);
		throw;
	}
}

std::string GameFiles::Load(const std::string& path)
{
	char* buffer = nullptr;
	unsigned int size = ProjectManager::Load(path, &buffer);
	std::unique_ptr<char[]> owned(buffer);
	if (!buffer || !size)
		throw std::runtime_error("Cannot load " + path);
	return {buffer, size};
}

fs::path GameFiles::Binaries()
{
	const char* path = SDL_GetBasePath();
	if (!path)
		throw std::runtime_error(SDL_GetError());
	return fs::path(reinterpret_cast<const char8_t*>(path));
}
