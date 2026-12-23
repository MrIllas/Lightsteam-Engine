#pragma once
#include <string>
#include <array>
#include <vector>
#include <filesystem>
#include "Nlohmann/json.hpp"

struct GameConfig
{
	std::string product = "My Game", company, version = "1.0.0";
	int width = 1280, height = 720;
	std::string mode = "Windowed";
	bool vsync = true, development = false, compressed = true;
	std::vector<std::string> scenes;
	std::array<std::string, 32> layers = {"Default", "TransparentFX", "Ignore Raycast", "", "Water", "UI"};
	void ValidateLayers() const;
	static bool ValidProductName(const std::string& product);
	void Validate() const;
	NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(GameConfig, product, company, version, width, height,
		mode, vsync, development, compressed, scenes, layers)
};

namespace GameFiles
{
	std::string Read(const std::filesystem::path& path);
	void Write(const std::filesystem::path& path, const std::string& data);
	void Replace(const std::filesystem::path& path, const std::string& data);
	std::string Load(const std::string& virtualPath);
	std::filesystem::path Binaries();
}
