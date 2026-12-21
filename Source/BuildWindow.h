#pragma once
#include "GameBuilder.h"
class ModuleScene;

class BuildWindow {
public:
    void init();
    void fileMenu(ModuleScene& scene);
    void draw(ModuleScene& scene);
private:
    GameBuilder::Settings settings;
    bool visible = false, failed = false;
    int selected = -1;
    std::string status, dialog, sceneError;
    std::filesystem::path lastBuild;
    void build(bool run);
    void report(std::string message, bool error);
    void addScene(const std::string& path);
    void choose(const std::string& action);
    void handleDialog(ModuleScene& scene);
    void options(ModuleScene& scene);
};
