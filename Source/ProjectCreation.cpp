#include "ProjectCreation.h"
#include "ProjectCatalog.h"

#include "Globals.h"
#include "Component.h"
#include "GameBuilder.h"
#include "LSUUID.h"
#include "SceneFormat.h"

#include <algorithm>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    using Json = nlohmann::ordered_json;

    Json mainScene()
    {
        const auto rootId = LS_UUID::Generate();
        const Json root = {
            {"Name", "Scene"},
            {"UUID", rootId},
            {"Components", Json::array()}
        };
        const Json transform = {
            {"Type", TRANSFORM},
            {"UUID", LS_UUID::Generate()},
            {"Active", true},
            {"Position", {0.0, 0.0, 0.0}},
            {"Rotation", {0.0, 0.0, 0.0}},
            {"Scale", {1.0, 1.0, 1.0}}
        };
        const Json camera = {
            {"Type", CAMERA},
            {"UUID", LS_UUID::Generate()},
            {"Active", true},
            {"Main_camera", true}
        };
        const Json node = {
            {"Name", "Main Camera"},
            {"UUID", LS_UUID::Generate()},
            {"Parent_UUID", rootId},
            {"Components", Json::array({transform, camera})}
        };
        Json scene = {{"GameObjects", Json::array({root, node})}};
        SceneFormat::validate(scene, true);
        return scene;
    }

    void publish(const fs::path& staging, const fs::path& directory)
    {
        struct Entry
        {
            fs::path source;
            fs::path destination;
        };

        std::vector<Entry> entries;
        for (const auto& file : fs::directory_iterator(staging))
            entries.push_back({file.path(), directory / file.path().filename()});

        std::partition(entries.begin(), entries.end(), [](const Entry& entry)
        {
            return entry.source.filename() != Projects::manifestFile;
        });

        for (const auto& file : fs::directory_iterator(directory))
        {
            if (file.path() != staging)
                throw std::runtime_error("The project folder is no longer empty.");
        }

        for (auto current = entries.begin(); current != entries.end(); ++current)
        {
            if (MoveFileW(current->source.c_str(), current->destination.c_str()))
                continue;

            const auto error = std::error_code(GetLastError(), std::system_category());
            while (current != entries.begin())
            {
                --current;
                MoveFileW(current->destination.c_str(), current->source.c_str());
            }
            throw fs::filesystem_error("Cannot publish project files", directory, error);
        }
    }
}

void Projects::populateEmptyFolder(
    const fs::path& directory,
    const std::function<void(const fs::path&)>& populate)
{
    if (!directory.is_absolute() || !directory.has_relative_path())
        throw std::runtime_error("Choose an absolute path for the project folder.");

    for (const auto& part : directory.relative_path())
    {
        if (part.empty() || part == "." || part == "..")
            continue;

        const auto& text = part.native();
        if (text.back() == L' ' || text.back() == L'.' || text.find_first_of(L"<>:\"|?*") != std::wstring::npos)
            throw std::runtime_error("Choose a valid Windows folder path.");
    }

    const auto root = fs::weakly_canonical(directory);
    if (!root.has_relative_path() || (fs::exists(root) && (!fs::is_directory(root) || !fs::is_empty(root))))
        throw std::runtime_error("Choose a new or empty project folder.");

    const auto staging = root / (".lightsteam-" + LS_UUID::Generate());
    const bool createdRoot = fs::create_directories(root);
    bool createdStaging = false;
    try
    {
        createdStaging = fs::create_directory(staging);
        if (!createdStaging)
            throw std::runtime_error("Cannot reserve a temporary folder for the project.");

        populate(staging);
        publish(staging, root);
    }
    catch (...)
    {
        std::error_code ignored;
        if (createdStaging) fs::remove_all(staging, ignored);
        if (createdRoot) fs::remove(root, ignored);
        throw;
    }

    std::error_code ignored;
    fs::remove(staging, ignored);
}

fs::path Projects::create(const fs::path& directory, const std::string& name)
{
    validateName(name);
    GameBuilder::Settings settings;
    settings.game.product = name;
    settings.game.scenes = {"Project/Scenes/Main.sc"};
    settings.game.validate();

    populateEmptyFolder(directory, [&](const fs::path& root)
    {
        fs::create_directory(root / "Assets");
        fs::create_directories(root / "Ember's Vault/Generated");
        fs::create_directories(root / "Ember's Vault/Attachments");
        GameFiles::write(root / ".gitignore", "/Ember's Vault/\n/.lightsteam/History/\n/.lightsteam/Undo/\n/.lightsteam/Trash/\n");
        GameFiles::write(root / settings.game.scenes.front(), mainScene().dump(4));
        GameFiles::write(root / "BuildSettings.json", Json(settings).dump(2));
        GameFiles::write(root / "AGENTS.md", "");
        writeManifest(root, name);
    });

    return fs::canonical(directory);
}
