#include "AudioTypes.h"
#include "GameConfig.h"
#include "ProjectManager.h"
#include "LSUUID.h"
#include <fstream>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <memory>
#include <SDL3/SDL.h>

namespace fs = std::filesystem;

namespace
{
	template<class Json>
	RenderProfile ReadProfile(const Json& value)
	{
		if (!value.is_number_integer() || value < -1 || value > 5)
			throw std::runtime_error("Expected a Standard 3D or Polyx rendering profile");
		const int id = value.template get<int>();
		if (id == int(RenderProfile::Inherit)) return RenderProfile::Inherit;
		if (id == int(RenderProfile::Polyx)) return RenderProfile::Polyx;
		// Old art presets (1-4) used the standard renderer. Keep authored materials.
		return RenderProfile::Standard;
	}
}

void from_json(const nlohmann::json& value, RenderProfile& profile)
{
	profile = ReadProfile(value);
}

void from_json(const nlohmann::ordered_json& value, RenderProfile& profile)
{
	profile = ReadProfile(value);
}

bool GameConfig::ValidProductName(const std::string& product)
{
	auto device = product.substr(0, product.find('.'));
	for (auto& ch : device)
	{
		ch = char(std::toupper(static_cast<unsigned char>(ch)));
	}
	const bool reserved = device == "NUL" || device == "AUX" || device == "CON" || device == "PRN" ||
		(device.size() == 4 && (device.starts_with("COM") || device.starts_with("LPT")) &&
			device.back() >= '1' && device.back() <= '9');
	return !reserved && !product.empty() && product.size() <= 120 &&
		product.find_first_of("\\/:*?\"<>|") == std::string::npos &&
		product.back() != '.' && product.back() != ' ' &&
		std::none_of(product.begin(), product.end(), [](unsigned char ch) { return ch < 32; });
}

void GameConfig::ValidateLayers() const
{
	const auto defaults = GameConfig{}.layers;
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
		if (!std::isfinite(axis) || std::abs(axis) > 1e6f) throw std::runtime_error("Gravity must be a finite acceleration.");
	}
	for (auto& [first, second] : ignoredCollisions)
	{
		if (first < 0 || first > 31 || second < 0 || second > 31) throw std::runtime_error("Ignored collisions must use layer indices from 0 to 31.");
	}
}

void GameConfig::Validate() const
{
	standardQuality.Validate();
	if (renderProfile != RenderProfile::Standard && renderProfile != RenderProfile::Polyx)
		throw std::runtime_error("Choose Standard 3D or Polyx for the project.");
	auto mixer = Audio::DefaultMixer();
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
	if (scenes.empty()) throw std::runtime_error("Add at least one saved scene to Build Settings.");
}

std::string GameFiles::Read(const fs::path& path)
{
	std::ifstream in(path, std::ios::binary | std::ios::ate);
	auto size = in.tellg();
	if (size < 0 || size > 0x7fffffff) throw std::runtime_error("Missing or oversized file: " + path.string());
	std::string data(size_t(size), '\0');
	if (!in.seekg(0).read(data.data(), data.size())) throw std::runtime_error("Cannot read " + path.string());
	return data;
}

void GameFiles::Write(const fs::path& path, const std::string& data)
{
	if (path.has_parent_path()) fs::create_directories(path.parent_path());
	std::ofstream out(path, std::ios::binary);
	out.write(data.data(), data.size());
	out.close();
	if (!out) throw std::runtime_error("Cannot write " + path.string());
}

void GameFiles::Replace(const fs::path& path, const std::string& data)
{
	auto temp = path;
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
	auto size = ProjectManager::Load(path, &buffer);
	std::unique_ptr<char[]> owned(buffer);
	if (!buffer || !size) throw std::runtime_error("Cannot load " + path);
	return {buffer, size};
}

fs::path GameFiles::Binaries()
{
	auto path = SDL_GetBasePath();
	if (!path) throw std::runtime_error(SDL_GetError());
	return fs::path(reinterpret_cast<const char8_t*>(path));
}
