#pragma once
#include "Nlohmann/json.hpp"
#include <memory>
class GameObject;

namespace SceneFormat
{
	bool IsAssetPath(const std::string& path);
	void Validate(const nlohmann::ordered_json& scene, bool requireCamera);
	nlohmann::ordered_json CreateDefault(); // The starting scene of new projects and new scenes.
	std::unique_ptr<GameObject> Instantiate(const nlohmann::ordered_json& objects, bool instance);
}
