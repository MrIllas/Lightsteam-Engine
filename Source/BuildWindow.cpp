#include "BuildWindow.h"
#include "Authoring.h"
#include "ModuleScene.h"
#include "ModuleResources.h"
#include "ImGuiUtils.h"
#include "misc/cpp/imgui_stdlib.h"
#include "ImGuiFileDialog/ImGuiFileDialog.h"
#include <algorithm>
#include <shellapi.h>

namespace fs = std::filesystem;

void BuildWindow::init()
{
    try { settings = GameBuilder::loadSettings(); }
    catch (const std::exception& e) { report(std::string("Cannot read BuildSettings.json. ") + e.what(), true); }
}

void BuildWindow::report(std::string message, bool error)
{
    visible = true;
    failed = error;
    status = std::move(message);
    LOG(error ? LOG_TYPE::ERRO : LOG_TYPE::SUCCESS, "%s", status.c_str());
}

void BuildWindow::build(bool run)
{
    visible = true;
    try {
        GameBuilder::saveSettings(settings);
        auto result=Authoring::project().build(settings);
        if (!result.ok) throw std::runtime_error(result.message());
        lastBuild=result.data.at("executable").get<std::string>();
        if (run) GameBuilder::launch(lastBuild);
        report((run ? "Launched " : "Built ") + lastBuild.string(), false);
    } catch (const std::exception& e) { report(e.what(), true); }
}

void BuildWindow::addScene(const std::string& path)
{
    auto& scenes = settings.game.scenes;
    auto found = std::find(scenes.begin(), scenes.end(), path);
    selected = int(found - scenes.begin());
    if (found == scenes.end()) scenes.push_back(path);
    std::erase(settings.disabledScenes, path);
}

void BuildWindow::choose(const std::string& action)
{
    if (!dialog.empty()) return;
    dialog = action;
    IGFD::FileDialogConfig config;
    config.path = "Project/Scenes";
    const char* filter = ".sc";
    if (action == "Output folder") { config.path = "."; filter = nullptr; }
    else if (action == "Application icon") { config.path = "."; filter = ".ico"; }
    else if (action == "Save Scene As") config.flags = ImGuiFileDialogFlags_ConfirmOverwrite;
    else config.flags = ImGuiFileDialogFlags_ReadOnlyFileNameField;
    config.flags |= ImGuiFileDialogFlags_Modal;
    ImGuiFileDialog::Instance()->OpenDialog(action, action, filter, config);
}

void BuildWindow::handleDialog(ModuleScene& scene)
{
    auto picker = ImGuiFileDialog::Instance();
    if (dialog.empty() || !picker->Display(dialog, ImGuiWindowFlags_NoCollapse, {540, 360})) return;
    try {
        if (picker->IsOk()) {
            if (dialog == "Output folder") settings.output = picker->GetCurrentPath();
            else if (dialog == "Application icon") settings.icon = picker->GetFilePathName();
            else {
                auto path = fs::relative(picker->GetFilePathName()).generic_string();
                if (!path.starts_with("Project/Scenes/") || !path.ends_with(".sc"))
                    throw std::runtime_error("Choose a .sc file inside Project/Scenes.");
                if (dialog == "Add Scene") addScene(path);
                else {
                    auto result=Authoring::project().sceneFile(scene,path,dialog=="Save Scene As");
                    if (!result.ok) sceneError=result.message();
                }
            }
        }
    } catch (const std::exception& e) { sceneError = e.what(); }
    picker->Close();
    dialog.clear();
}

void BuildWindow::fileMenu(ModuleScene& scene)
{
    ImGui::BeginDisabled(scene.Playing());
    if (ImGui::MenuItem("New Scene")) scene.NewScene();
    if (ImGui::MenuItem("Open Scene...")) choose("Open Scene");
    if (ImGui::MenuItem("Save Scene")) {
        if (scene.CurrentPath().empty()) choose("Save Scene As");
        else if (auto result=Authoring::project().sceneFile(scene,scene.CurrentPath(),true); !result.ok) sceneError=result.message();
    }
    if (ImGui::MenuItem("Save Scene As...")) choose("Save Scene As");
    ImGui::EndDisabled();
    ImGui::Separator();
    if (ImGui::MenuItem("Build Settings...", "Ctrl+Shift+B")) visible = true;
    if (ImGui::MenuItem("Build Game")) build(false);
    if (ImGui::MenuItem("Build and Run", "Ctrl+B")) build(true);
    ImGui::Separator();
}

void BuildWindow::options(ModuleScene& scene)
{
    auto& game = settings.game;
    ImGui::TextDisabled("WINDOWS x64     /     VULKAN");
    ImGui::PushItemWidth(-160);
    ImGui::InputText("Product name", &game.product);
    ImGui::InputText("Company", &game.company);
    ImGui::InputText("Version", &game.version);
    ImGui::InputTextWithHint("##icon", "Optional .ico file", &settings.icon);
    ImGui::SameLine();
    if (ImGui::Button("Application icon...")) choose("Application icon");
    ImGui::SeparatorText("Scenes in build");
    ImGui::TextWrapped("Builds use saved scenes and materials. The first checked scene starts the game.");
    auto& scenes = game.scenes;
    if (ImGui::BeginListBox("##scenes", {-1, ImGui::GetTextLineHeightWithSpacing() * 5})) {
        int buildIndex = 0;
        for (int i = 0; i < int(scenes.size()); ++i) {
            ImGui::PushID(i);
            auto& disabled = settings.disabledScenes;
            bool enabled = std::find(disabled.begin(), disabled.end(), scenes[i]) == disabled.end();
            if (ImGui::Checkbox("##enabled", &enabled)) {
                if (enabled) std::erase(disabled, scenes[i]);
                else disabled.push_back(scenes[i]);
            }
            ImGui::SameLine();
            auto label = (enabled ? std::to_string(buildIndex) : "-") + "   " + scenes[i];
            if (enabled && buildIndex++ == 0) label += "   (Startup)";
            if (ImGui::Selectable(label.c_str(), selected == i)) selected = i;
            ImGui::PopID();
        }
        ImGui::EndListBox();
    }
    ImGui::BeginDisabled(scene.CurrentPath().empty());
    if (ImGui::Button("Add Open Scene")) addScene(scene.CurrentPath());
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Add Scene...")) choose("Add Scene");
    ImGui::SameLine();
    ImGui::BeginDisabled(selected < 0);
    if (ImGui::Button("Remove")) {
        std::erase(settings.disabledScenes, scenes[selected]);
        scenes.erase(scenes.begin() + selected);
        selected = -1;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(selected < 1);
    if (ImGui::Button("Up")) { std::swap(scenes[selected], scenes[selected-1]); --selected; }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(selected < 0 || selected + 1 >= int(scenes.size()));
    if (ImGui::Button("Down")) { std::swap(scenes[selected], scenes[selected+1]); ++selected; }
    ImGui::EndDisabled();
    if (ImGui::CollapsingHeader("Additional resources")) {
        ImGui::TextWrapped("Include assets loaded dynamically. Scene dependencies are included automatically.");
        auto& ids = settings.include;
        auto& resources = ResourceProperties::Instance()->resources;
        for (auto& [id, resource] : resources) {
            if (!resource || resource->GetAssetsFile().empty() || resource->GetType() == RESOURCE_TYPE::UNKNOWN ||
                resource->GetType() == RESOURCE_TYPE::SCENE) continue;
            auto match = std::find(ids.begin(), ids.end(), id);
            bool enabled = match != ids.end();
            if (ImGui::Checkbox((resource->GetAssetsFile() + "##" + id).c_str(), &enabled)) {
                if (enabled) ids.push_back(id);
                else ids.erase(match);
            }
        }
        if (ImGui::Button("Clear additional resources")) ids.clear();
    }
    ImGui::SeparatorText("Display");
    int size[] = {game.width, game.height};
    if (ImGui::InputInt2("Resolution", size)) { game.width = size[0]; game.height = size[1]; }
    if (ImGui::BeginCombo("Window mode", game.mode.c_str())) {
        for (auto mode : {"Windowed", "Borderless", "Fullscreen"})
            if (ImGui::Selectable(mode, game.mode == mode)) game.mode = mode;
        ImGui::EndCombo();
    }
    ImGui::Checkbox("VSync", &game.vsync);
    ImGui::SeparatorText("Build options");
    ImGui::Checkbox("Development build", &game.development);
    ImGui::SameLine();
    ImGui::Checkbox("Include debug symbols", &settings.symbols);
    ImGui::Checkbox("Compress game data", &game.compressed);
    ImGui::InputText("##output", &settings.output);
    ImGui::SameLine();
    if (ImGui::Button("Output folder...")) choose("Output folder");
    ImGui::PopItemWidth();
    if (ImGui::Button("Save Settings")) {
        try {
            GameBuilder::saveSettings(settings);
            report("Saved BuildSettings.json", false);
        } catch (const std::exception& e) { report(e.what(), true); }
    }
    ImGui::SameLine();
    if (ImGui::Button("Build")) build(false);
    ImGui::SameLine();
    if (ImGui::Button("Build and Run")) build(true);
    if (!lastBuild.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Show in Explorer"))
            ShellExecuteW(nullptr, L"open", lastBuild.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    if (!status.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, failed ? ImVec4(1,.48f,.38f,1) : ImVec4(.44f,.9f,.61f,1));
        ImGui::TextWrapped("%s", status.c_str());
        ImGui::PopStyleColor();
    }
}

void BuildWindow::draw(ModuleScene& scene)
{
    if (dialog.empty()) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_B)) visible = true;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_B)) build(true);
    }
    if (visible) {
        ImGui::SetNextWindowSize({580, 685}, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints({455, 320}, {FLT_MAX, FLT_MAX});
        if (ImGui::BeginEditorWindow("Build Settings", &visible)) options(scene);
        ImGui::End();
    }
    handleDialog(scene);
    if (!sceneError.empty()) ImGui::OpenPopup("Scene error");
    if (ImGui::BeginPopupModal("Scene error", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(sceneError.c_str());
        if (ImGui::Button("OK")) { sceneError.clear(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
}
