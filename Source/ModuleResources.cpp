#include "ModuleResources.h"
#include "Application.h"
#include "GameConfig.h"

#include "ModuleFileSystem.h"

#include "LSUUID.h"

#include "ResourceTexture.h"
#include "ResourceModel.h"
#include "ResourceMesh.h"
#include "ResourceShader.h"
#include "ResourceMaterial.h"
#include "ProjectManager.h"
#include "ProjectFolder.h"

#include "TextureImporter.h"
#include "MeshImporter.h"
#include "ShaderManager.h"

#pragma region ResourceProperties
ResourceProperties::ResourceProperties()
{
}

ResourceProperties* ResourceProperties::Instance()
{
	if (instance == nullptr) instance = new ResourceProperties();

	return instance;
}

void ResourceProperties::Delete()
{
	if (instance != nullptr)
	{
		RELEASE(instance);
	}
}


Resource* ResourceProperties::CreateResource(std::string assetsPath, RESOURCE_TYPE type, std::string uuid)
{
	Resource* toReturn = nullptr;

	if (uuid.compare("NULL") == 0)
	{
		uuid = LS_UUID::Generate();
	}

	//std::string uuid = LS_UUID::Generate();

	switch (type)
	{
		case RESOURCE_TYPE::TEXTURE: toReturn = new ResourceTexture(uuid); break;
		case RESOURCE_TYPE::MODEL: toReturn = new ResourceModel(uuid); break;
		case RESOURCE_TYPE::MESH: toReturn = new ResourceMesh(uuid); break;
		case RESOURCE_TYPE::SHADER: toReturn = new ResourceShader(uuid); break;
		case RESOURCE_TYPE::MATERIAL: toReturn = new ResourceMaterial(uuid); break;
		default: toReturn = new Resource(uuid, RESOURCE_TYPE::UNKNOWN); break;
	}

	if (toReturn != nullptr)
	{
		toReturn->SetAssetsFile(assetsPath);
	}

	return toReturn;
}

Resource* ResourceProperties::LoadResource(const std::string UID)
{
	if (resources.count(UID) == 0)
		return nullptr;

	Resource* toReturn = resources[UID];

	if (toReturn == nullptr)
		return nullptr;

	if (toReturn->GetRC() == 0)
		LoadFileIntoResource(toReturn);

	toReturn->IncreaseRC();

	return toReturn;
}

void ResourceProperties::LoadFileIntoResource(Resource* resource)
{
	switch (resource->GetType())
	{
		case RESOURCE_TYPE::TEXTURE:
		{
			ResourceTexture* resText = (ResourceTexture*)resource;
			resText->LoadToMemory();
		}
		break;
		case RESOURCE_TYPE::MATERIAL:
		{
			ResourceMaterial* resMat = (ResourceMaterial*)resource;
			resMat->LoadToMemory();
		}
		break;
		case RESOURCE_TYPE::SHADER:
		{
			ShaderManager::ImportFromProject(static_cast<ResourceShader*>(resource));
		}
		break;
		case RESOURCE_TYPE::MODEL:
		{
			ResourceModel* resModel = (ResourceModel*)resource;
			resModel->LoadToMemory();
		}
		break;
		case RESOURCE_TYPE::MESH:
		{
			ResourceMesh* resMesh = (ResourceMesh*)resource;
			MeshImporter::ImportMeshFromProject(resMesh);
		}
		break;
		break;
	}
}

ResourceProperties* ResourceProperties::instance = nullptr;
#pragma endregion Resource Properties singleton struct


ModuleResources::ModuleResources(Application* app, bool start_enabled) : Module(app, start_enabled)
{
	name = "Resources";
}

ModuleResources::~ModuleResources()
{
}

bool ModuleResources::Init()
{
	resProps = ResourceProperties::Instance();
	if (App->game) {
        auto database = nlohmann::json::parse(GameFiles::load("ResourceDatabase.json"));
        if (!database.is_object()) throw std::runtime_error("Invalid resource database.");
        for (auto& [id, item] : database.items()) {
            auto resource = resProps->CreateResource("", item.at("type").get<RESOURCE_TYPE>(), id);
            resource->SetProjectFile(item.at("path"));
            resource->SetName(item.at("name"));
            resource->SetVersion(item.at("version"));
            if (resource->GetType() == RESOURCE_TYPE::MESH)
                static_cast<ResourceMesh*>(resource)->modelUuid = item.at("model");
            if (resource->GetType() == RESOURCE_TYPE::SHADER)
                static_cast<ResourceShader*>(resource)->binaryFormat = ShaderManager::VulkanFormat;
            resProps->resources.emplace(id, resource);
        }
        return true;
    }
    fsProps = FileSystemProperties::Instance();

	resProps->requestFullFolderFileCheck = true;

	return true;
}

bool ModuleResources::Start()
{
	return true;
}

bool ModuleResources::CleanUp()
{
	// Parent metadata refers to mesh resources. Serialize before releasing any child.
    for (auto& [id, resource] : resProps->resources)
        if (!App->game && resource) resource->Save();
    for (auto& [id, resource] : resProps->resources)
        if (resource && resource->GetType() == RESOURCE_TYPE::MATERIAL) resource->CleanInstance();

	for (auto const& res : resProps->resources)
	{
		if (res.second != nullptr)
		{
			if (res.second->GetType() != RESOURCE_TYPE::MATERIAL) res.second->CleanInstance();
			RELEASE(resProps->resources[res.first]);
		}
	}
	resProps->resources.clear();

	RELEASE(resProps);

	ShaderManager::Shutdown();
	return true;
}

UpdateStatus ModuleResources::PreUpdate()
{
	if (App->game) return UPDATE_CONTINUE;
	//Checks if all the files on the current folder have a meta and creates/loads Resources.
	if (resProps->requestFolderFileCheck)
	{
		FolderFileCheck(fsProps->currentFolder);
		resProps->requestFolderFileCheck = false;
	}

	if (resProps->requestFullFolderFileCheck)
	{
		FolderFileCheck(fsProps->rootFolder, true);
		resProps->requestFullFolderFileCheck = false;
	}

	//Delete Plan delete
	if (!resProps->planDeleteLib.empty())
	{
		for (int i = 0; i < resProps->planDeleteLib.size(); ++i)
		{
			resProps->planDeleteLib[i]->CleanInstance();
			RELEASE(resProps->planDeleteLib[i]);

		}
		resProps->planDeleteLib.clear();
	}
	
	return UPDATE_CONTINUE;
}

UpdateStatus ModuleResources::Update()
{

	return UPDATE_CONTINUE;
}

UpdateStatus ModuleResources::PostUpdate()
{

	return UPDATE_CONTINUE;
}

void ModuleResources::ImportFile(Resource* resource)
{
	switch (resource->GetType())
	{
		case RESOURCE_TYPE::TEXTURE: TextureImporter::ImportToProject((ResourceTexture*)resource); break;
		case RESOURCE_TYPE::MODEL: importModel(static_cast<ResourceModel*>(resource)); break;
		case RESOURCE_TYPE::SHADER: ShaderManager::ImportToProject((ResourceShader*)resource); break;
		case RESOURCE_TYPE::MATERIAL: 
			ResourceMaterial* aux = (ResourceMaterial*)resource;
			aux->ImportToProject();
				break;
	}

	resource->Save();
}

void ModuleResources::UnloadResource(Resource* resource)
{
	std::string uuid = resource->GetUUID();

	RELEASE(resource);
	resProps->resources.erase(uuid);
}

void ModuleResources::FolderFileCheck(ProjectFolder* folder, bool fullCheck)
{
	for (int i = 0; i < folder->projectItem.size(); ++i)
	{
		// Script metadata and file operations are owned by the editor's document service.
		if (!_stricmp(folder->projectItem[i]->extension.c_str(), "cs")) continue;
		if (folder->projectItem[i]->resUuid.empty())
		{
			Resource* res = resProps->CreateResource(folder->projectItem[i]->path, GetResourceType(folder->projectItem[i]->extension));
			//Check for meta, if it doesn't has meta file, create it.
			if (!folder->projectItem[i]->hasMeta)
			{
				folder->projectItem[i]->hasMeta = true;
			}
			else
			{
				//Load meta file
				res->Load();
			}
			
			//Import the file if the meta doesn't have a direction to the project file or the project file can't be found.
			const bool oldShader = res->GetType() == RESOURCE_TYPE::SHADER &&
                static_cast<ResourceShader*>(res)->binaryFormat != ShaderManager::VulkanFormat;
            if (oldShader || res->GetProjectFile().empty() || !ProjectManager::Exists(res->GetProjectFile()))
			{
				res->CleanInstance();
				ImportFile(res); //Imports to project
			}

			resProps->resources[res->GetUUID()] = res;

			folder->projectItem[i]->resUuid = res->GetUUID();
		}
	}

	if (fullCheck)
	{
		for (int k = 0; k < folder->children.size(); ++k)
		{
			FolderFileCheck(folder->children[k], fullCheck);
		}
	}

}

RESOURCE_TYPE ModuleResources::GetResourceType(std::string extension)
{
	switch (str2int(extension.c_str()))
	{
		case str2int("dds"):
		case str2int("DDS"):
		case str2int("png"):
		case str2int("PNG"):
		case str2int("tga"):
		case str2int("TGA"):
			return RESOURCE_TYPE::TEXTURE;
		case str2int("fbx"):
		case str2int("FBX"):
		case str2int("dae"):
		case str2int("DAE"):
			return RESOURCE_TYPE::MODEL;
		case str2int("mh"):
			return RESOURCE_TYPE::MESH;
		case str2int("sc"):
		case str2int("SC"):
			return RESOURCE_TYPE::SCENE;
		case str2int("lss"):
		case str2int("LSS"):
		case str2int("shader"):
		case str2int("SHADER"):
			return RESOURCE_TYPE::SHADER;
		case str2int("material"):
		case str2int("MATERIAL"):
		case str2int("mat"):
		case str2int("MAT"):
			return RESOURCE_TYPE::MATERIAL;
		default:
			return RESOURCE_TYPE::UNKNOWN;
	}
}

void ModuleResources::LoadEngineResources()
{

}