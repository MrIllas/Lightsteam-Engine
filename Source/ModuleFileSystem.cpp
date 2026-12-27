#include "Application.h"
#include "GameConfig.h"
#include "EmberPaths.h"
#include "ModuleFileSystem.h"
#include <SDL3/SDL.h>
#include <algorithm>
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
std::unique_ptr<FileSystemProperties> FileSystemProperties::instance;

FileSystemProperties::FileSystemProperties()
{
	rootFolder = AddRoot({"Assets", "Assets", FolderAccess::All});
	packagesFolder = AddRoot({"Packages", "Packages", FolderAccess::ReadOnly});
}

FileSystemProperties* FileSystemProperties::Instance()
{
	if (!instance)
	{
		instance = std::make_unique<FileSystemProperties>();
	}
	return instance.get();
}

void FileSystemProperties::Delete()
{
	instance.reset();
}

ProjectFolder* FileSystemProperties::AddRoot(const LibraryRoot& root)
{
	roots.push_back(std::make_unique<ProjectFolder>(root.path, root.name, nullptr, root.access));
	return roots.back().get();
}

namespace
{
	bool ContainsFolder(const std::string& root, const std::string& path)
	{
		return path == root || (path.size() > root.size() && path.compare(0, root.size(), root) == 0 && path[root.size()] == '/');
	}
}

const std::vector<std::unique_ptr<ProjectFolder>>& FileSystemProperties::Roots() const
{
	return roots;
}

std::vector<ProjectFolder*> FileSystemProperties::AssetRoots() const
{
	std::vector<ProjectFolder*> assets;
	for (const auto& root : roots)
	{
		if (root.get() != packagesFolder)
		{
			assets.push_back(root.get());
		}
	}
	return assets;
}

ProjectFolder* FileSystemProperties::RootOf(const std::string& path) const
{
	for (const auto& root : roots)
	{
		if (ContainsFolder(root->path, path))
		{
			return root.get();
		}
	}
	return nullptr;
}

unsigned FileSystemProperties::AccessOf(const std::string& path) const
{
	ProjectFolder* folder = RootOf(path);
	if (!folder)
	{
		return FolderAccess::None;
	}
	while (folder->path != path)
	{
		const auto next = std::ranges::find_if(folder->children, [&](const ProjectFolder* child)
		{
			return ContainsFolder(child->path, path);
		});
		if (next == folder->children.end())
		{
			break;
		}
		folder = *next;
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

	ProjectManager::Init(*fsProps->rootFolder);
	ProjectManager::FolderSystemUpdate(fsProps->packagesFolder, true);

	return true;
}

void ModuleFileSystem::RegisterLibraryRoot(const LibraryRoot& root)
{
	if (!fsProps)
	{
		throw std::runtime_error("The project filesystem is not ready.");
	}
	if (root.name.empty() || root.path.empty() || root.path.find_first_of("/\\:") != std::string::npos ||
		root.path == "." || root.path == ".." || root.path == "Assets" || root.path == "Packages" ||
		root.path == ".lightsteam" || root.path == "Ember's Vault" || root.path == "Project")
	{
		throw std::runtime_error("Invalid module Library root.");
	}
	if (fsProps->RootOf(root.path))
	{
		return;
	}
	std::error_code error;
	const std::u8string native(root.path.begin(), root.path.end());
	std::filesystem::create_directories(std::filesystem::path(native), error);
	if (error)
	{
		throw std::runtime_error("Cannot create Library root " + root.path + ": " + error.message());
	}
	ProjectManager::FolderSystemUpdate(fsProps->AddRoot(root), true);
}

bool ModuleFileSystem::CleanUp()
{
	ProjectManager::CleanUp();
	FileSystemProperties::Delete();
	fsProps = nullptr;
	RELEASE(textImp);
	return true;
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

	auto type = ModuleResources::GetResourceType(extension);
	if (IsEditorDocument(type) || type == RESOURCE_TYPE::AUDIO_CLIP || type == RESOURCE_TYPE::AUDIO_PLAYLIST ||
		type == RESOURCE_TYPE::ANIMATION_DATA || type == RESOURCE_TYPE::MODEL || type == RESOURCE_TYPE::RENDER_PROFILE)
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
			LOG(LOG_TYPE::ERRO, "Cannot import asset. Check the file and destination name.");
			return;
		}
	}
	else
	{
		switch (Str2int(extension.c_str()))
		{
			case Str2int("cs"):
			case Str2int("dds"):
			case Str2int("hdr"):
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
