#include "ProjectCreation.h"
#include "ProjectCatalog.h"

#include "Globals.h"
#include "Component.h"
#include "ComponentLight.h"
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

	constexpr char mainScenePath[] = "Assets/Scenes/Main.sc";

	Json MainScene()
	{
		const auto rootId = LS_UUID::Generate();
		const Json root = {
			{"Name", "Scene"},
			{"UUID", rootId},
			{"Components", Json::array()}};
		const Json transform = {
			{"Type", TRANSFORM},
			{"UUID", LS_UUID::Generate()},
			{"Active", true},
			{"Position", {0.0, 0.0, 0.0}},
			{"Rotation", {0.0, 0.0, 0.0}},
			{"Scale", {1.0, 1.0, 1.0}}};
		const Json camera = {
			{"Type", CAMERA},
			{"UUID", LS_UUID::Generate()},
			{"Active", true},
			{"Main_camera", true}};
		const Json node = {
			{"Name", "Main Camera"},
			{"UUID", LS_UUID::Generate()},
			{"Parent_UUID", rootId},
			{"Components", Json::array({transform, camera})}};
		Json sunTransform = transform;
		sunTransform["UUID"] = LS_UUID::Generate();
		sunTransform["Position"] = {0.0, 3.0, 0.0};
		sunTransform["Rotation"] = {50.0, -30.0, 0.0};
		const Json light = {
			{"Type", LIGHT},
			{"UUID", LS_UUID::Generate()},
			{"Active", true},
			{"Light", LightSettings().Save()}};
		const Json sun = {
			{"Name", "Directional Light"},
			{"UUID", LS_UUID::Generate()},
			{"Parent_UUID", rootId},
			{"Components", Json::array({sunTransform, light})}};
		Json scene = {{"GameObjects", Json::array({root, node, sun})}};
		SceneFormat::Validate(scene, true);
		return scene;
	}

	void Publish(const fs::path& staging, const fs::path& directory)
	{
		struct Entry
		{
			fs::path source;
			fs::path destination;
		};

		std::vector<Entry> entries;
		for (const auto& file : fs::directory_iterator(staging))
		{
			entries.push_back({file.path(), directory / file.path().filename()});
		}

		std::partition(entries.begin(), entries.end(), [](const Entry& entry)
		{
			return entry.source.filename() != Projects::manifestFile;
		});

		for (const auto& file : fs::directory_iterator(directory))
		{
			if (file.path() != staging)
			{
				throw std::runtime_error("The project folder is no longer empty.");
			}
		}

		for (auto current = entries.begin(); current != entries.end(); ++current)
		{
			if (MoveFileW(current->source.c_str(), current->destination.c_str()))
			{
				continue;
			}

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

void Projects::PopulateEmptyFolder(
	const fs::path& directory,
	const std::function<void(const fs::path&)>& populate)
{
	if (!directory.is_absolute() || !directory.has_relative_path())
	{
		throw std::runtime_error("Choose an absolute path for the project folder.");
	}

	for (const auto& part : directory.relative_path())
	{
		if (part.empty() || part == "." || part == "..")
		{
			continue;
		}

		const auto& text = part.native();
		if (text.back() == L' ' || text.back() == L'.' || text.find_first_of(L"<>:\"|?*") != std::wstring::npos)
		{
			throw std::runtime_error("Choose a valid Windows folder path.");
		}
	}

	const auto root = fs::weakly_canonical(directory);
	if (!root.has_relative_path() || (fs::exists(root) && (!fs::is_directory(root) || !fs::is_empty(root))))
	{
		throw std::runtime_error("Choose a new or empty project folder.");
	}

	const auto staging = root / (".lightsteam-" + LS_UUID::Generate());
	const bool createdRoot = fs::create_directories(root);
	bool createdStaging = false;
	try
	{
		createdStaging = fs::create_directory(staging);
		if (!createdStaging)
		{
			throw std::runtime_error("Cannot reserve a temporary folder for the project.");
		}

		populate(staging);
		Publish(staging, root);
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

std::string Projects::StartupScene(GameBuilder::Settings& settings, bool settingsLoaded)
{
	auto available = [](const std::string& path)
	{
		return SceneFormat::IsAssetPath(path) && fs::is_regular_file(FromUtf8(path));
	};

	if (fs::is_regular_file(lastSceneFile))
	{
		auto last = GameFiles::Read(lastSceneFile);
		if (available(last)) return last;
	}
	for (const auto& path : settings.game.scenes)
	{
		if (std::ranges::find(settings.disabledScenes, path) != settings.disabledScenes.end()) continue;
		if (available(path)) return path;
	}

	std::string first;
	fs::create_directories("Assets");
	for (auto it = fs::recursive_directory_iterator("Assets"); it != fs::recursive_directory_iterator(); ++it)
	{
		if (GetFileAttributesW(it->path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
		{
			it.disable_recursion_pending();
			continue;
		}
		if (it->path().extension() != ".sc" || !it->is_regular_file()) continue;
		const auto name = it->path().generic_u8string();
		const std::string path(name.begin(), name.end());
		if (first.empty() || path < first) first = path;
	}
	if (!first.empty()) return first;
	if (!SceneFormat::IsAssetPath(mainScenePath)) throw std::runtime_error("Cannot create the initial scene in Assets/Scenes.");

	const auto temporary = fs::path("Assets/Scenes") / (LS_UUID::Generate() + ".tmp");
	try
	{
		GameFiles::Write(temporary, MainScene().dump(4));
		if (!MoveFileW(temporary.c_str(), fs::path(mainScenePath).c_str()))
		{
			throw std::runtime_error("Cannot create Assets/Scenes/Main.sc.");
		}
	}
	catch (...)
	{
		std::error_code ignored;
		fs::remove(temporary, ignored);
		throw;
	}
	if (settingsLoaded)
	{
		settings.game.scenes = {mainScenePath};
		settings.disabledScenes.clear();
		GameBuilder::SaveSettings(settings);
	}
	return mainScenePath;
}

fs::path Projects::Create(const fs::path& directory, const std::string& name)
{
	ValidateName(name);
	GameBuilder::Settings settings;
	settings.game.product = name;
	settings.game.scenes = {mainScenePath};
	settings.game.Validate();

	PopulateEmptyFolder(directory, [&](const fs::path& root)
	{
		fs::create_directory(root / "Assets");
		fs::create_directories(root / "Ember's Vault/Generated");
		fs::create_directories(root / "Ember's Vault/Attachments");
		GameFiles::Write(root / ".gitignore", "/Ember's Vault/\n/.lightsteam/History/\n/.lightsteam/Undo/\n/.lightsteam/Trash/\n");
		GameFiles::Write(root / settings.game.scenes.front(), MainScene().dump(4));
		GameFiles::Write(root / "BuildSettings.json", Json(settings).dump(2));
		GameFiles::Write(root / "AGENTS.md", "");
		WriteManifest(root, name);
	});

	return fs::canonical(directory);
}
