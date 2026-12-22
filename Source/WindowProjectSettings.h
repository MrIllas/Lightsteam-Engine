#pragma once
#include "WindowSettings.h"
#include "EmberSkillUI.h"
#include "GameBuilder.h"
class ModuleScene;

class WindowProjectSettings : public WindowSettings {
    friend class ProjectHistory;
    friend struct EmberEditor;
    friend class ModuleEditor;
public:
    explicit WindowProjectSettings(ModuleScene& scene);
    const char* SettingsKey() const override { return "ProjectSettings"; }
    void FileMenu();
    void Shortcuts();
    void Dialogs();
    void SavePending();

private:
    ModuleScene& scene;
    Ember::ProjectInstructions instructions;
    GameBuilder::Settings settings;
    bool failed = false, loaded = false, dirty = false, saveFailed = false;
    ImGuiID pendingInput = 0;
    int selectedScene = -1;
    std::string status, dialog, sceneError;
    std::filesystem::path lastBuild;
    void Load();
    bool DrawStatus() override;
    bool PageEnabled(const Category& page) const override { return loaded || (page.group && strcmp(page.group, "Ember") == 0); }
    void DrawText(std::string& value, const char* picker = nullptr);
    void DrawScenes();
    void DrawResources();
    void DrawBuild();
    void build(bool run);
    void report(std::string message, bool error);
    void addScene(const std::string& path);
    void choose(const std::string& action);
    void handleDialog();
};
