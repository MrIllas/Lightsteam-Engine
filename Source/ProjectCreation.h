#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace Projects
{
    std::filesystem::path create(const std::filesystem::path& directory, const std::string& name);

    void populateEmptyFolder(
        const std::filesystem::path& directory,
        const std::function<void(const std::filesystem::path&)>& populate);
}
