#pragma once
#include "Nlohmann/json.hpp"
#include "RenderProfile.h"
#include "Resource.h"
#include <filesystem>
#include <memory>
#include <string>
class GameObject;

namespace SceneFormat
{
	bool IsAssetPath(const std::string& path);
	void Validate(const nlohmann::ordered_json& scene, bool requireCamera);
	// The starting scene of new projects and new scenes. Polyx starts with an orthographic pixel grid.
	nlohmann::ordered_json CreateDefault(GraphicsPipeline pipeline = GraphicsPipeline::Rasterized);
	// Writes a new asset next to the scene, named after it. Returns the asset ID.
	std::string CreateAsset(const std::filesystem::path& project, const std::string& scenePath, const std::string& extension,
		RESOURCE_TYPE type, const nlohmann::ordered_json& data);
	std::unique_ptr<GameObject> Instantiate(const nlohmann::ordered_json& objects, bool instance);
}
