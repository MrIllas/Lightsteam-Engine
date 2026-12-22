#include "Application.h"
#include "GameConfig.h"
#include "EmberPaths.h"
#include "ModuleFileSystem.h"
#include <SDL3/SDL.h>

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
#pragma endregion File System Properties singleton struct

ModuleFileSystem::ModuleFileSystem(Application* app, bool start_enabled) : Module(app, start_enabled)
{
	name = "FileSystem";
}

ModuleFileSystem::~ModuleFileSystem()
{
	
}

bool ModuleFileSystem::Init()
{
	if (App->game) {
        textImp = new TextureImporter();
        return PHYSFS_init(nullptr) && ProjectManager::AddPath(
            App->game->compressed ? "Game_Data/Resources.pak" : "Game_Data");
    }
    SDL_SetEventEnabled(SDL_EVENT_DROP_FILE, true);


	textImp = new TextureImporter();

	fsProps = FileSystemProperties::Instance();
	resProps = ResourceProperties::Instance();
	sProps = SceneProperties::Instance();

	fsProps->rootFolder = new ProjectFolder("Assets", "Assets", nullptr);
	ProjectManager::Init(*fsProps->rootFolder);
	fsProps->packagesFolder = new ProjectFolder("Packages", "Packages", nullptr);
	ProjectManager::FolderSystemUpdate(fsProps->packagesFolder, true);

	return true;
}

bool ModuleFileSystem::CleanUp()
{
	bool ret = true;

	ProjectManager::CleanUp();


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
	if (Ember::vaultPath(path)) {
		LOG(LOG_TYPE::ATTENTION, "Use Import to Library in Ember's Vault.");
		return;
	}
	if (fsProps->currentFolder->ReadOnly()) return;
	std::string extension = "";

	//Find last dot
	size_t pos = path.find_last_of(".");
	//make sure the poisition is valid
	if (pos != std::string::npos)
		extension = path.substr(pos + 1);

	if (IsEditorDocument(ModuleResources::GetResourceType(extension)))
	{
		const auto nativePath = [](const std::string& value) {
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
	else switch (str2int(extension.c_str()))
	{
		case str2int("cs"):
		case str2int("fbx"):
		case str2int("dds"):
		case str2int("png"):
		case str2int("shader"):
		case str2int("lss"):
		{
			ProjectManager::Copy(path, fsProps->currentFolder->path);
		}
			break;
		case str2int("jpg"):
			LOG(LOG_TYPE::ERRO, "ERROR: JPG format not supported!");
			break;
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
#pragma endregion Save & Load of Settings
