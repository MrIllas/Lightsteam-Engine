#pragma once
#include "GameConfig.h"
#include <functional>

class Application;
class Camera;
class GameObject;
namespace Scripts {
    using Json = nlohmann::ordered_json;
    // UTF-8 request borrowed for one call. Each side copies the reply before releasing it.
    Json invoke(const Json& request);
    GameObject* find(GameObject* root, const std::string& id);
    Json snapshot(GameObject* root);
    void start(Application& app, const std::filesystem::path& assembly);
    using GizmoFields = std::function<void(const std::string&, const Json&)>;
    void drawGizmos(Application&, const std::string& assembly, const std::string& selected, const GizmoFields&);
    bool hasGameGizmos();
    void beginGameFrame();
    void drawGameGizmos(Camera&, float x, float y, float width, float height, bool hovered);
    void closePreview();
    void bind();
    void leave();
    void stop();
    void step(float delta, bool tick = false);
    bool running();
    extern const Json* syntheticInput;
    extern bool gameFocused;
    extern Json messages;
}
