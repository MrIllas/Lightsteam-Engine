#pragma once
#include "GameConfig.h"

class Application;
class GameObject;
namespace Scripts {
    using Json = nlohmann::ordered_json;
    // UTF-8 request borrowed for one call. Each side copies the reply before releasing it.
    Json invoke(const Json& request);
    GameObject* find(GameObject* root, const std::string& id);
    Json snapshot(GameObject* root);
    void start(Application& app, const std::filesystem::path& assembly);
    void bind();
    void leave();
    void stop();
    void step(float delta, bool tick = false);
    bool running();
    extern bool gameFocused;
    extern Json messages;
}
