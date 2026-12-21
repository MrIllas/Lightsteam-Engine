#pragma once
#include <string>
#include <vector>
#include <filesystem>
#include "Nlohmann/json.hpp"

struct GameConfig {
    std::string product = "My Game", company, version = "1.0.0";
    int width = 1280, height = 720;
    std::string mode = "Windowed";
    bool vsync = true, development = false, compressed = true;
    std::vector<std::string> scenes;
    static bool validProductName(const std::string& product);
    void validate() const;
    NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(GameConfig, product, company, version, width, height,
        mode, vsync, development, compressed, scenes)
};

namespace GameFiles {
    std::string read(const std::filesystem::path& path);
    void write(const std::filesystem::path& path, const std::string& data);
    void replace(const std::filesystem::path& path, const std::string& data);
    std::string load(const std::string& virtualPath);
    std::filesystem::path binaries();
}
