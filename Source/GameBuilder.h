#pragma once
#include "GameConfig.h"

namespace GameBuilder {
    struct Settings {
        GameConfig game;
        std::string output = "Builds", icon;
        bool symbols = false;
        std::vector<std::string> include, disabledScenes;
        NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(Settings, game, output, icon, symbols, include, disabledScenes)
    };
    Settings loadSettings();
    void saveSettings(const Settings& settings);
    std::filesystem::path build(const Settings& settings);
    void launch(const std::filesystem::path& executable);
    int commandLine();
}
