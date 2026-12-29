#pragma once
#include <string>
#include <array>
#include <vector>
#include <filesystem>
#include "Nlohmann/json.hpp"
#include "RenderProfile.h"
#include "PostSettings.h"
#include "Pipelines/Polyx/PolyxSettings.h"
#include "Pipelines/RayTracing/RayQuality.h"

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(StandardQuality, renderScale, dynamicResolution, minRenderScale,
	frameBudget, temporalUpscaling, shadowResolution, shadowDistance,
	antiAliasing, ambientOcclusion, occlusionRadius, occlusionSamples,
	gtao, contactShadows, softShadows, screenReflections, cacheShadows)

struct GraphicsProfile
{
	std::string id;
	std::string name = "Default";
	GraphicsPipeline pipeline = GraphicsPipeline::Rasterized;
	bool startup = true;
	bool includeInBuild = false;
	std::string postProcessing;
	StandardQuality quality;
	PolyxQuality polyx;
	RayQuality rays;
	int giBudget = 5, volumeSteps = 16;
};

struct GraphicsSettings
{
	GraphicsSettings(GraphicsPipeline initial = GraphicsPipeline::Rasterized);
	GraphicsPipeline pipeline;
	std::vector<GraphicsProfile> profiles;

	const GraphicsProfile& Active() const;
	GraphicsProfile& Active();
	void SetPipeline(GraphicsPipeline next);
	bool Select(const std::string& id);
	void SetDefault(const std::string& id);
	void Create(const std::string& name, bool duplicate);
	void Remove(const std::string& id);
	void Validate(bool packaged = false) const;
	void PrepareBuild();

private:
	// A temporary preview or player selection must never replace the project default.
	size_t selected = 0;
};

void from_json(const nlohmann::json& value, GraphicsSettings& settings);
void from_json(const nlohmann::ordered_json& value, GraphicsSettings& settings);
void to_json(nlohmann::json& value, const GraphicsSettings& settings);
void to_json(nlohmann::ordered_json& value, const GraphicsSettings& settings);

struct GameConfig
{
	std::string product = "My Game", company, version = "1.0.0";
	int width = 1280, height = 720;
	GraphicsSettings graphics;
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
	NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(GameConfig, product, company, version, width, height, graphics, uiBackend, uiTheme, uiScale,
												reducedMotion, mode, vsync, development, compressed, scenes, layers, gravity,
												ignoredCollisions, audio, gameId)
};

namespace GameFiles
{
	std::string Read(const std::filesystem::path& path);
	void Write(const std::filesystem::path& path, const std::string& data);
	void Replace(const std::filesystem::path& path, const std::string& data);
	std::string Load(const std::string& virtualPath);
	std::filesystem::path Binaries();
}
