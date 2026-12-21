#pragma once
#include "Nlohmann/json.hpp"
#include <memory>
class GameObject;

namespace SceneFormat {
    void validate(const nlohmann::ordered_json& scene, bool requireCamera);
    std::unique_ptr<GameObject> instantiate(const nlohmann::ordered_json& objects, bool instance);
}
