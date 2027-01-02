#include "ProjectCatalog.h"
#include "RenderingPackage.h"

#include "BackgroundJobManager.h"
#include "GameConfig.h"
#include "Globals.h"
#include "LSUUID.h"
#include "ModuleEvolveEmber.h"
#include "ProjectCreation.h"
#include "ProjectManager.h"
#include "Primitives.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <memory>
#include <string_view>

namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;

namespace
{
	Json ReadManifest(const fs::path& root)
	{
		const std::filesystem::path path = root / Projects::manifestFile;
		if (!fs::is_regular_file(path))
		{
			throw std::runtime_error("Select a Lightsteam project containing project.lightsteam.");
		}

		Json data = Json::parse(GameFiles::Read(path), nullptr, false);
		if (!data.is_object() || data["format"] != 1 || !data["name"].is_string() || !data["engineVersion"].is_string())
		{
			throw std::runtime_error("Invalid or unsupported project.lightsteam file.");
		}

		Projects::ValidateName(data.at("name").get<std::string>());
		return data;
	}

	fs::path CatalogPath()
	{
		std::unique_ptr<char, decltype(&SDL_free)> preferences(SDL_GetPrefPath("Lightsteam", "Engine"), SDL_free);
		if (!preferences)
		{
			throw std::runtime_error(SDL_GetError());
		}

		return Projects::FromUtf8(preferences.get()) / "projects.json";
	}

	using Roots = std::vector<fs::path>;

	class CatalogLock
	{
	public:
		CatalogLock()
		{
			handle = CreateMutexW(nullptr, FALSE, L"Local\\LightsteamProjectCatalog");
			if (!handle)
			{
				throw std::runtime_error("Cannot lock the project list.");
			}
			const unsigned long result = WaitForSingleObject(handle, 3000);
			if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED)
			{
				CloseHandle(handle);
				throw std::runtime_error("The project list is busy. Please try again.");
			}
		}

		CatalogLock(const CatalogLock&) = delete;
		CatalogLock& operator=(const CatalogLock&) = delete;

		~CatalogLock()
		{
			ReleaseMutex(handle);
			CloseHandle(handle);
		}

	private:
		HANDLE handle = nullptr;
	};

	bool SamePath(const fs::path& first, const fs::path& second)
	{
		return _wcsicmp(first.c_str(), second.c_str()) == 0;
	}

	Roots ReadRoots(bool beforeWrite = false)
	{
		const std::filesystem::path file = CatalogPath();
		if (!fs::exists(file))
		{
			return {};
		}

		const nlohmann::ordered_json data = Json::parse(GameFiles::Read(file), nullptr, false);
		Roots roots;
		if (data.is_array())
		{
			for (const nlohmann::ordered_json& value : data)
			{
				if (!value.is_string())
				{
					continue;
				}

				const std::filesystem::path directory = Projects::FromUtf8(value.get<std::string>());
				if (directory.is_absolute() && directory == directory.lexically_normal() &&
					directory.native().find(L'\0') == std::wstring::npos)
				{
					roots.push_back(directory);
				}
			}
		}

		if (beforeWrite && (!data.is_array() || roots.size() != data.size()))
		{
			fs::copy_file(file, file.parent_path() / ("projects-" + LS_UUID::Generate() + ".bak"));
		}
		return roots;
	}

	void WriteRoots(const Roots& roots)
	{
		Json data = Json::array();
		for (const std::filesystem::path& root : roots)
		{
			data.push_back(Projects::Utf8(root));
		}

		GameFiles::Replace(CatalogPath(), data.dump(2));
	}

	bool MissingManifest(const fs::path& root)
	{
		std::error_code error;
		const std::filesystem::file_status status = fs::status(root / Projects::manifestFile, error);
		return status.type() == fs::file_type::not_found;
	}

	fs::file_time_type ModifiedTime(const fs::path& root)
	{
		std::filesystem::file_time_type modified = fs::last_write_time(root / Projects::manifestFile);
		const std::filesystem::path config = root / "Resources/config.xml";
		std::error_code error;
		fs::recursive_directory_iterator next(root, fs::directory_options::skip_permission_denied, error);
		const fs::recursive_directory_iterator end;
		while (!error && next != end)
		{
			const std::filesystem::directory_entry& entry = *next;
			const std::filesystem::path& path = entry.path();
			if (next.depth() == 0)
			{
				const std::filesystem::path top = path.filename();
				if (top == ".lightsteam" || top == "Ember's Vault" || top == "Packages" || top == "Builds" || top == ".git" ||
					top == "Project" || top == "imgui.ini" || top == "imgui-workspace.ini")
				{
					next.disable_recursion_pending();
					next.increment(error);
					continue;
				}
			}
			std::error_code status;
			if (entry.is_regular_file(status) && path.extension() != ".meta" && path != config)
			{
				const std::filesystem::file_time_type stamp = entry.last_write_time(status);
				if (!status)
				{
					modified = std::max(modified, stamp);
				}
			}
			next.increment(error);
		}
		return modified;
	}

	void SeedDefault(const fs::path& destination)
	{
		if (fs::exists(destination))
		{
			return;
		}

		const std::filesystem::path defaults = GameFiles::Binaries() / "Resources/Defaults";
		fs::copy_file(defaults / destination.filename(), destination, fs::copy_options::skip_existing);
	}

	void RefreshPackageMesh(const fs::path& root, const fs::path& source, const fs::path& destination)
	{
		// Update the read-only mesh without replacing its metadata or resource IDs.
		if (fs::exists(destination) && GameFiles::Read(destination) == GameFiles::Read(source))
			return;
		fs::copy_file(source, destination, fs::copy_options::overwrite_existing);

		// The editor imports a model again when its imported file is missing.
		fs::path metadata = destination;
		metadata += ".meta";
		if (!fs::exists(metadata))
			return;
		const Json data = Json::parse(GameFiles::Read(metadata), nullptr, false);
		if (!data.contains("Project Filepath") || !data.at("Project Filepath").is_string())
			return;
		const fs::path imported = Projects::ImportedModel(root, data.at("Project Filepath"));
		if (!imported.empty())
			fs::remove(imported);
	}

	bool Inside(const fs::path& folder, const fs::path& target)
	{
		for (std::filesystem::path path = target; path.has_relative_path(); path = path.parent_path())
		{
			if (SamePath(path, folder))
			{
				return true;
			}
		}
		return false;
	}

	void CopyContents(const fs::path& source, const fs::path& destination, bool projectRoot = false)
	{
		BackgroundJobManager::ThrowIfCancelled();
		if (GetFileAttributesW(source.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
		{
			throw std::runtime_error("Cannot duplicate a linked or inaccessible path: " + Projects::Utf8(source));
		}

		if (fs::is_regular_file(source))
		{
			fs::copy_file(source, destination);
			return;
		}

		fs::create_directory(destination);
		for (const std::filesystem::directory_entry& file : fs::directory_iterator(source))
		{
			if (projectRoot && SamePath(file.path().filename(), "Scripts"))
			{
				continue;
			}

			CopyContents(file.path(), destination / file.path().filename());
		}
	}

	void CopyProjectIcon(Json& settings, const fs::path& original, const fs::path& destination, Projects::CopyMode mode)
	{
		const std::filesystem::path icon = Projects::FromUtf8(settings.value("icon", ""));
		if (icon.empty() || !fs::is_regular_file(original / icon))
		{
			return;
		}

		const std::filesystem::path resolved = fs::canonical(original / icon);
		if (Inside(original / "Ember's Vault", resolved) ||
			(mode == Projects::CopyMode::Practice && Inside(original / ModuleEvolveEmber::DeclaredRoot().path, resolved)))
		{
			settings["icon"] = "";
			return;
		}
		if (!Inside(original, resolved))
		{
			return;
		}

		const std::filesystem::path relative = fs::relative(resolved, original);
		if (relative.empty() || relative.is_absolute() || *relative.begin() == "..")
		{
			throw std::runtime_error("Cannot copy the project icon.");
		}

		const std::filesystem::path target = destination / relative;
		if (!fs::exists(target))
		{
			fs::create_directories(target.parent_path());
			fs::copy_file(resolved, target);
		}
		settings["icon"] = Projects::Utf8(relative);
	}

	std::vector<std::string_view> VersionParts(std::string_view version)
	{
		std::vector<std::string_view> parts;
		while (true)
		{
			const size_t end = version.find('.');
			std::string_view part = version.substr(0, end);
			if (part.empty() || part.find_first_not_of("0123456789") != part.npos)
			{
				return {};
			}
			while (part.size() > 1 && part.front() == '0')
			{
				part.remove_prefix(1);
			}
			parts.push_back(part);
			if (end == version.npos)
			{
				return parts;
			}
			version.remove_prefix(end + 1);
		}
	}
}

int Projects::CompareVersions(const std::string& left, const std::string& right)
{
	const std::vector<std::string_view> first = VersionParts(left);
	const std::vector<std::string_view> second = VersionParts(right);
	if (first.empty() && second.empty())
	{
		return _stricmp(left.c_str(), right.c_str());
	}
	if (first.empty() || second.empty())
	{
		return first.empty() ? 1 : -1;
	}

	for (size_t i = 0; i < std::max(first.size(), second.size()); ++i)
	{
		const std::string_view a = i < first.size() ? first[i] : "0";
		const std::string_view b = i < second.size() ? second[i] : "0";
		if (a.size() != b.size())
		{
			return a.size() < b.size() ? -1 : 1;
		}
		if (a != b)
		{
			return a.compare(b);
		}
	}
	return 0;
}

void Projects::RenameProject(const fs::path& root, const std::string& name)
{
	ValidateName(name);
	nlohmann::ordered_json manifest = ReadManifest(root);
	if (manifest["name"] != name)
	{
		manifest["name"] = name;
		GameFiles::Replace(root / manifestFile, manifest.dump(2));
	}
}

fs::path Projects::Duplicate(const fs::path& source, const fs::path& destination, const std::string& name, CopyMode mode)
{
	ValidateName(name);
	const std::filesystem::path original = ImportProject(source);
	if (Inside(original, fs::weakly_canonical(destination)))
	{
		throw std::runtime_error("Choose a destination outside the original project.");
	}

	PopulateEmptyFolder(destination, [&](const fs::path& root)
	{
		Roots roots = {"Assets", "Packages", "Project"};
		if (mode != CopyMode::Practice)
		{
			roots.push_back(ModuleEvolveEmber::DeclaredRoot().path);
		}
		for (const fs::path& folder : roots)
		{
			if (fs::exists(original / folder))
			{
				CopyContents(original / folder, root / folder, folder == "Project");
			}
			else
			{
				fs::create_directory(root / folder);
			}
		}

		if (fs::exists(original / "AGENTS.md"))
			CopyContents(original / "AGENTS.md", root / "AGENTS.md");
		else
			GameFiles::Write(root / "AGENTS.md", "");
		const std::filesystem::path vault = original / "Ember's Vault";
		if (mode == CopyMode::Full && fs::is_directory(vault))
		{
			CopyContents(vault, root / "Ember's Vault");
		}
		GameFiles::Write(root / ".gitignore", "/Ember's Vault/\n/.lightsteam/History/\n/.lightsteam/Undo/\n/.lightsteam/Trash/\n");
		const std::filesystem::path buildFile = original / "BuildSettings.json";
		if (fs::is_regular_file(buildFile))
		{
			nlohmann::ordered_json settings = Json::parse(GameFiles::Read(buildFile));
			settings["output"] = "Builds";
			settings["game"]["gameId"] = LS_UUID::Generate();
			CopyProjectIcon(settings, original, root, mode);
			GameFiles::Write(root / "BuildSettings.json", settings.dump(2));
		}
		WriteManifest(root, name);
	});

	return fs::canonical(destination);
}

void Projects::Remember(const fs::path& directory)
{
	const std::filesystem::path root = ImportProject(directory);
	CatalogLock lock;
	std::vector<std::filesystem::path> roots = ReadRoots(true);
	for (const std::filesystem::path& existing : roots)
	{
		if (SamePath(existing, root))
		{
			return;
		}
	}
	roots.push_back(root);
	WriteRoots(roots);
}

void Projects::Forget(const fs::path& directory)
{
	CatalogLock lock;
	std::vector<std::filesystem::path> roots = ReadRoots(true);
	std::erase_if(roots, [&](const fs::path& root)
	{
		return SamePath(root, directory);
	});
	WriteRoots(roots);
}

void Projects::RemoveMissing()
{
	CatalogLock lock;
	std::vector<std::filesystem::path> roots = ReadRoots(true);
	std::erase_if(roots, MissingManifest);
	WriteRoots(roots);
}

std::vector<Projects::Entry> Projects::List()
{
	std::vector<Entry> entries;
	for (const std::filesystem::path& root : ReadRoots())
	{
		Projects::Entry& entry = entries.emplace_back();
		entry.root = root;
		entry.version = "?";
		entry.missing = MissingManifest(root);
		if (entry.missing)
		{
			entry.name = "Missing Project";
			entry.error = "The project file is missing.";
			continue;
		}

		try
		{
			const nlohmann::ordered_json data = ReadManifest(root);
			entry.name = data.at("name").get<std::string>();
			entry.version = data.at("engineVersion").get<std::string>();
			entry.versionMismatch = !MatchesEngineVersion(entry.version);
			entry.modified = ModifiedTime(root);
		}
		catch (const std::exception& failure)
		{
			entry.name = "Unavailable Project";
			entry.error = failure.what();
		}
	}

	return entries;
}

std::string Projects::EngineVersion()
{
	return std::to_string(ENGINE_VERSION_MAJOR) + "." + std::to_string(ENGINE_VERSION_MINOR) + "." + std::to_string(ENGINE_VERSION_PATCH);
}

bool Projects::MatchesEngineVersion(const std::string& version)
{
	return CompareVersions(version, EngineVersion()) == 0;
}

std::string Projects::Utf8(const fs::path& path)
{
	const std::u8string bytes = path.u8string();
	return std::string(bytes.begin(), bytes.end());
}

fs::path Projects::FromUtf8(const std::string& value)
{
	return fs::path(std::u8string(value.begin(), value.end()));
}

fs::path Projects::ImportedModel(const fs::path& root, const std::string& path)
{
	const fs::path relative = FromUtf8(path);
	if (relative.parent_path() != PROJECT_MODELS || relative.extension() != ".mdl")
		return {};
	const fs::path file = fs::canonical(root) / relative;
	std::error_code error;
	if (fs::canonical(file, error) != file || !fs::is_regular_file(file, error))
		return {};
	return file;
}

static fs::path LightsteamDirectory()
{
	const char* documents = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
	if (!documents)
	{
		throw std::runtime_error(SDL_GetError());
	}

	return Projects::FromUtf8(documents) / "Lightsteam";
}

fs::path Projects::DefaultDirectory()
{
	std::filesystem::path projects = LightsteamDirectory() / "Projects";
	if (fs::exists(projects / manifestFile))
		throw std::runtime_error("Projects is an existing project. Choose a different parent.");
	return projects;
}

fs::path Projects::VaultDirectory()
{
	return LightsteamDirectory() / "Vault";
}

bool Projects::InAssetVault(const fs::path& path)
{
	if (!SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS))
		return false;
	const std::filesystem::path root = fs::weakly_canonical(VaultDirectory());
	const std::filesystem::path file = fs::weakly_canonical(path);
	std::filesystem::path::iterator part = file.begin();
	for (const std::filesystem::path& folder : root)
	{
		if (part == file.end() || _wcsicmp(part->c_str(), folder.c_str()) != 0)
			return false;
		++part;
	}
	return true;
}

void Projects::ValidateName(const std::string& name)
{
	if (name.empty() || name.front() == ' ' || name.back() == ' ')
	{
		throw std::runtime_error("Enter a project name without leading or trailing spaces.");
	}

	if (!GameConfig::ValidProductName(name))
	{
		throw std::runtime_error("Choose a valid Windows folder name of at most 120 bytes.");
	}
}

void Projects::WriteManifest(const fs::path& root, const std::string& name)
{
	ValidateName(name);
	const Json data = {{"format", 1}, {"name", name}, {"engineVersion", EngineVersion()}};
	GameFiles::Replace(root / manifestFile, data.dump(2));
}

void Projects::UpdateEngineVersion(const fs::path& root)
{
	nlohmann::ordered_json manifest = ReadManifest(root);
	const std::string version = EngineVersion();
	if (CompareVersions(manifest.at("engineVersion").get<std::string>(), version) == 0)
	{
		return;
	}
	manifest["engineVersion"] = version;
	GameFiles::Replace(root / manifestFile, manifest.dump(2));
}

void Projects::MarkOpened(const fs::path& root)
{
	// The time only sorts the list, so a read-only project still opens.
	std::error_code error;
	fs::last_write_time(root / manifestFile, fs::file_time_type::clock::now(), error);
}

fs::path Projects::ImportProject(const fs::path& selection)
{
	if (selection.empty() || !selection.is_absolute())
	{
		throw std::runtime_error("Select project.lightsteam or its containing folder.");
	}

	std::filesystem::path root = fs::canonical(selection);
	if (!fs::is_directory(root))
	{
		if (_wcsicmp(root.filename().c_str(), L"project.lightsteam") != 0)
		{
			throw std::runtime_error("Select a file named project.lightsteam.");
		}

		root = root.parent_path();
	}

	ReadManifest(root);
	return root;
}

std::string Projects::PrepareEditor(const fs::path& root)
{
	if (InAssetVault(root))
		throw std::runtime_error("Move the project outside the shared Vault before opening it.");
	const nlohmann::ordered_json data = ReadManifest(root);
	fs::create_directories(root / "Assets");
	fs::create_directories(root / "Resources");
	for (const std::pair<const std::string, std::string>& pathEntry : RenderingPackage::Files())
	{
		const std::string& path = pathEntry.first;
		const std::string& text = pathEntry.second;
		const std::filesystem::path file = root / RenderingPackage::root / path;
		if (!fs::exists(file) || GameFiles::Read(file) != text)
			GameFiles::Replace(file, text);
	}
	const std::filesystem::path primitives = root / Primitives::folder;
	const std::filesystem::path meshes = GameFiles::Binaries() / "Resources/Meshes";
	fs::create_directories(primitives);
	const std::filesystem::path preview = root / Primitives::materialPreview;
	RefreshPackageMesh(root, meshes / preview.filename(), preview);
	for (const Primitives::Shape& shape : Primitives::shapes)
	{
		RefreshPackageMesh(root, meshes / "Primitives" / shape.file, primitives / shape.file);
	}
	if (!fs::exists(primitives / Primitives::material))
	{
		GameFiles::Write(primitives / Primitives::material, "");
	}
	SeedDefault(root / "Resources/config.xml");
	return data.at("name").get<std::string>();
}

namespace Projects
{
	bool Entry::Available() const
	{
		return !missing && error.empty();
	}
}
