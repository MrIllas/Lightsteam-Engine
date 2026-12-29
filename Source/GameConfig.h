#pragma once
#include <string>
#include <array>
#include <vector>
#include <filesystem>
#include "Nlohmann/json.hpp"
#include "RenderProfile.h"
#include "PostSettings.h"

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(StandardQuality, renderScale, dynamicResolution, minRenderScale,
	frameBudget, temporalUpscaling, shadowResolution, shadowDistance,
	antiAliasing, ambientOcclusion, occlusionRadius, occlusionSamples,
	gtao, contactShadows, softShadows, screenReflections, cacheShadows)

struct GameConfig
{
	std::string product = "My Game", company, version = "1.0.0";
	int width = 1280, height = 720;
	RenderProfile renderProfile = RenderProfile::Standard;
	std::string renderProfileAsset;
	StandardQuality standardQuality;
	nlohmann::ordered_json audio = nlohmann::ordered_json::object();
	std::string gameId;
	std::string uiBackend = "GPU", uiTheme;
	float uiScale = 1;
	bool reducedMotion = false;
	std::string mode = "Windowed";
	bool vsync = true, development = false, compressed = true;
	std::vector<std::string> scenes;
	std::array<std::string, 32> layers = {"Default", "TransparentFX", "Ignore Raycast", "", "Water", "UI"};
	// Metres per second squared.
	std::array<float, 3> gravity = {0, -9.81f, 0};
	// Pairs of layer indices that pass through each other.
	std::vector<std::array<int, 2>> ignoredCollisions;
	void ValidateLayers() const;
	void ValidatePhysics() const;
	static bool ValidProductName(const std::string& product);
	void Validate() const;
	NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(GameConfig, product, company, version, width, height, renderProfile, renderProfileAsset, uiBackend, uiTheme, uiScale,
												reducedMotion, mode, vsync, development, compressed, scenes, layers, gravity,
												ignoredCollisions, audio, gameId, standardQuality)
};

namespace GameFiles
{
	std::string Read(const std::filesystem::path& path);
	void Write(const std::filesystem::path& path, const std::string& data);
	void Replace(const std::filesystem::path& path, const std::string& data);
	std::string Load(const std::string& virtualPath);
	std::filesystem::path Binaries();
}
