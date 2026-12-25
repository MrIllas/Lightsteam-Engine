#include "Application.h"
#include "GameConfig.h"
#include "EmberPaths.h"
#include "ModuleFileSystem.h"
#include <SDL3/SDL.h>
#include <filesystem>
#include <stdexcept>

#include "PhysFS/include/physfs.h"

#include "ProjectFolder.h"
#include "ProjectManager.h"
#include "TextureImporter.h"

#include "ModuleResources.h"
#include "ModuleScene.h"
#include "GameObject.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTexture.h"


#pragma region FileSystemProperties
FileSystemProperties::FileSystemProperties()
{
}

FileSystemProperties* FileSystemProperties::Instance()
{
	if (instance == nullptr) instance = new FileSystemProperties();

	return instance;
}

void FileSystemProperties::Delete()
{
	if (instance != nullptr)
	{
		RELEASE(instance);
	}
}


FileSystemProperties* FileSystemProperties::instance = nullptr;

namespace
{
	bool ContainsFolder(const std::string& root, const std::string& path)
	{
		return path == root || (path.size() > root.size() && path.compare(0, root.size(), root) == 0 && path[root.size()] == '/');
	}
}

std::vector<ProjectFolder*> FileSystemProperties::Roots() const
{
	std::vector<ProjectFolder*> roots;
	if (rootFolder) roots.push_back(rootFolder);
	if (packagesFolder) roots.push_back(packagesFolder);
	for (ProjectFolder* root : moduleRoots)
	{
		if (root) roots.push_back(root);
	}
	return roots;
}

std::vector<ProjectFolder*> FileSystemProperties::AssetRoots() const
{
	std::vector<ProjectFolder*> roots;
	for (ProjectFolder* root : Roots())
	{
		if (root && root != packagesFolder) roots.push_back(root);
	}
	return roots;
}

ProjectFolder* FileSystemProperties::RootOf(const std::string& path) const
{
	ProjectFolder* best = nullptr;
	for (ProjectFolder* root : Roots())
	{
		if (!ContainsFolder(root->path, path)) continue;
		if (!best || root->path.size() > best->path.size()) best = root;
	}
	return best;
}

unsigned FileSystemProperties::AccessOf(const std::string& path) const
{
	ProjectFolder* folder = RootOf(path);
	if (!folder) return FolderAccess::None;
	bool deeper = true;
	while (deeper)
	{
		deeper = false;
		for (ProjectFolder* child : folder->children)
		{
			if (!ContainsFolder(child->path, path)) continue;
			folder = child;
			deeper = true;
			break;
		}
	}
	return folder->access;
}

bool FileSystemProperties::IsProjectPath(const std::string& path) const
{
	return RootOf(path) != nullptr;
}

bool FileSystemProperties::IsAssetPath(const std::string& path) const
{
	ProjectFolder* root = RootOf(path);
	return root != nullptr && root != packagesFolder;
}

bool FileSystemProperties::CanUserRead(const std::string& path) const
{
	return (AccessOf(path) & FolderAccess::UserRead) != 0;
}

bool FileSystemProperties::CanUserWrite(const std::string& path) const
{
	return (AccessOf(path) & FolderAccess::UserWrite) != 0;
}

bool FileSystemProperties::CanAIRead(const std::string& path) const
{
	return (AccessOf(path) & FolderAccess::AIRead) != 0;
}

bool FileSystemProperties::CanAIWrite(const std::string& path) const
{
	return (AccessOf(path) & FolderAccess::AIWrite) != 0;
}
#pragma endregion File System Properties singleton struct

ModuleFileSystem::ModuleFileSystem(Application* app, bool startEnabled) : Module(app, startEnabled)
{
	name = "FileSystem";
}

ModuleFileSystem::~ModuleFileSystem()
{
}

bool ModuleFileSystem::Init()
{
	if (app->game)
	{
		textImp = new TextureImporter();
		return PHYSFS_init(nullptr) && ProjectManager::AddPath(app->game->compressed ? "Game_Data/Resources.pak" : "Game_Data");
	}
	SDL_SetEventEnabled(SDL_EVENT_DROP_FILE, true);


	textImp = new TextureImporter();

	fsProps = FileSystemProperties::Instance();
	resProps = ResourceProperties::Instance();
	sProps = SceneProperties::Instance();

	fsProps->rootFolder = new ProjectFolder("Assets", "Assets", nullptr, FolderAccess::All);
	ProjectManager::Init(*fsProps->rootFolder);
	fsProps->packagesFolder = new ProjectFolder("Packages", "Packages", nullptr, FolderAccess::ReadOnly);
	ProjectManager::FolderSystemUpdate(fsProps->packagesFolder, true);

	return true;
}

void ModuleFileSystem::RegisterLibraryRoot(const LibraryRoot& root)
{
	if (!fsProps) throw std::runtime_error("The project filesystem is not ready.");
	if (root.name.empty() || root.path.empty() || root.path.find_first_of("/\\") != std::string::npos ||
		root.path == "." || root.path == ".." || root.path == "Assets" || root.path == "Packages" ||
		root.path == ".lightsteam" || root.path == "Ember's Vault" || root.path == "Project")
	{
		throw std::runtime_error("Invalid module Library root.");
	}
	for (ProjectFolder* existing : fsProps->moduleRoots)
	{
		if (existing->path == root.path) return;
	}
	std::error_code error;
	const std::u8string native(root.path.begin(), root.path.end());
	std::filesystem::create_directories(std::filesystem::path(native), error);
	if (error) throw std::runtime_error("Cannot create Library root " + root.path + ": " + error.message());
	ProjectFolder* folder = new ProjectFolder(root.path, root.name, nullptr, root.access);
	ProjectManager::FolderSystemUpdate(folder, true);
	fsProps->moduleRoots.push_back(folder);
}

bool ModuleFileSystem::CleanUp()
{
	bool ret = true;

	ProjectManager::CleanUp();


	if (fsProps)
	{
		for (ProjectFolder* root : fsProps->moduleRoots)
		{
			RELEASE(root);
		}
		fsProps->moduleRoots.clear();
	}
	if (fsProps && fsProps->rootFolder != nullptr) RELEASE(fsProps->rootFolder);
	if (fsProps && fsProps->packagesFolder != nullptr) RELEASE(fsProps->packagesFolder);
	RELEASE(fsProps);

	RELEASE(textImp);

	return ret;
}

UpdateStatus ModuleFileSystem::PreUpdate()
{

	return UPDATE_CONTINUE;
}

UpdateStatus ModuleFileSystem::Update()
{


	return UPDATE_CONTINUE;
}

UpdateStatus ModuleFileSystem::PostUpdate()
{


	return UPDATE_CONTINUE;
}

void ModuleFileSystem::DragAndDrop(std::string path)
{
	if (onDrop) onDrop();
	if (Ember::VaultPath(path))
	{
		LOG(LOG_TYPE::ATTENTION, "Use Import to Library in Ember's Vault.");
		return;
	}
	if (fsProps->currentFolder->ReadOnly()) return;
	std::string extension = "";

	// Find last dot
	size_t pos = path.find_last_of(".");
	// make sure the poisition is valid
	if (pos != std::string::npos)
	{
		extension = path.substr(pos + 1);
	}

	if (IsEditorDocument(ModuleResources::GetResourceType(extension)))
	{
		const auto nativePath = [](const std::string& value)
		{
			return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(value.data()), value.size()));
		};
		const auto source = nativePath(path);
		const auto target = nativePath(fsProps->currentFolder->path) / source.filename();
		std::error_code error;
		if (std::filesystem::exists(target.wstring() + L".meta", error) || error ||
			!std::filesystem::copy_file(source, target, error))
		{
			LOG(LOG_TYPE::ERRO, "Cannot import document. Check the file and destination name.");
			return;
		}
	}
	else
	{
		switch (Str2int(extension.c_str()))
		{
			case Str2int("cs"):
			case Str2int("fbx"):
			case Str2int("dds"):
			case Str2int("png"):
			case Str2int("shader"):
			case Str2int("lss"):
			{
				ProjectManager::Copy(path, fsProps->currentFolder->path);
			}
			break;
			case Str2int("jpg"):
				LOG(LOG_TYPE::ERRO, "ERROR: JPG format not supported!");
				break;
		}
	}
	ProjectManager::FolderSystemUpdate(fsProps->currentFolder);
	resProps->requestFolderFileCheck = true;
}

#pragma region Save/Load Settings
void ModuleFileSystem::LoadSettingsData(pugi::xml_node& load)
{
}

void ModuleFileSystem::SaveSettingsData(pugi::xml_node& save)
{
}
#pragma endregion Save& Load of Settings
