#pragma once
#include "Nlohmann/json.hpp"
#include "RenderProfile.h"
#include <memory>
class GameObject;

namespace SceneFormat
{
	bool IsAssetPath(const std::string& path);
	void Validate(const nlohmann::ordered_json& scene, bool requireCamera);
	// The starting scene of new projects and new scenes. Polyx starts with an orthographic pixel grid.
	nlohmann::ordered_json CreateDefault(RenderProfile profile = RenderProfile::Standard);
	std::unique_ptr<GameObject> Instantiate(const nlohmann::ordered_json& objects, bool instance);
}
