#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace Projects
{
    inline constexpr char manifestFile[] = "project.lightsteam";

    struct Entry
    {
        std::filesystem::path root;
        std::string name;
        std::string version;
        std::filesystem::path icon;
        std::filesystem::file_time_type modified = std::filesystem::file_time_type::min();
        bool missing = false;
        std::string error;

        bool available() const { return !missing && error.empty(); }
    };

    std::vector<Entry> list();
    void remember(const std::filesystem::path& directory);
    void forget(const std::filesystem::path& directory);
    void removeMissing();
    void renameProject(const std::filesystem::path& root, const std::string& name);
    std::filesystem::path duplicate(const std::filesystem::path& source,
                                    const std::filesystem::path& destination,
                                    const std::string& name, bool includeVault = true);

    std::string engineVersion();
    std::string utf8(const std::filesystem::path& path);
    std::filesystem::path fromUtf8(const std::string& value);
    std::filesystem::path defaultDirectory();

    void validateName(const std::string& name);
    void writeManifest(const std::filesystem::path& root, const std::string& name);
    std::filesystem::path importProject(const std::filesystem::path& selection);
    std::string prepareEditor(const std::filesystem::path& root);
}
