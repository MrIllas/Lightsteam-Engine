#include "Tools/MiniaudioUtilities.h"
#include "Tools/NlohmannUtilities.h"
#include "AudioTypes.h"
#include "ModuleResources.h"
#include "RenderingPackage.h"
#include "Application.h"
#include "GameConfig.h"

#include "ModuleFileSystem.h"

#include "LSUUID.h"

#include "ResourceTexture.h"
#include "ResourceAnimation.h"
#include "ResourceModel.h"
#include "ResourceMesh.h"
#include "ResourceShader.h"
#include "ResourceMaterial.h"
#include "CameraAsset.h"
#include "ProjectManager.h"
#include "ProjectFolder.h"

#include "TextureImporter.h"
#include "MeshImporter.h"
#include "ShaderManager.h"
#include "ShaderGlobals.h"

#pragma region ResourceProperties
ResourceProperties::ResourceProperties()
{
}

ResourceProperties* ResourceProperties::Instance()
{
	if (instance == nullptr)
		instance = new ResourceProperties();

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

	// std::string uuid = LS_UUID::Generate();

	switch (type)
	{
		case RESOURCE_TYPE::TEXTURE:
			toReturn = new ResourceTexture(uuid);
			break;
		case RESOURCE_TYPE::MODEL:
			toReturn = new ResourceModel(uuid);
			break;
		case RESOURCE_TYPE::MESH:
			toReturn = new ResourceMesh(uuid);
			break;
		case RESOURCE_TYPE::SHADER:
			toReturn = new ResourceShader(uuid);
			break;
		case RESOURCE_TYPE::LIGHTING:
		case RESOURCE_TYPE::RENDER_PROFILE:
		case RESOURCE_TYPE::SKYBOX:
		case RESOURCE_TYPE::RENDER_TEXTURE:
			toReturn = new CameraAsset(uuid, type);
			break;
		case RESOURCE_TYPE::MATERIAL:
			toReturn = new ResourceMaterial(uuid);
			break;
		case RESOURCE_TYPE::AUDIO_CLIP:
			toReturn = new ResourceAudioClip(uuid);
			break;
		case RESOURCE_TYPE::ANIMATION_DATA:
			toReturn = new ResourceAnimation(uuid);
			break;
		case RESOURCE_TYPE::AUDIO_PLAYLIST:
		case RESOURCE_TYPE::SCENE:
		case RESOURCE_TYPE::UI_STYLE:
		case RESOURCE_TYPE::UI_THEME:
		case RESOURCE_TYPE::UI_ANIMATION:
		case RESOURCE_TYPE::UI_FONT:
		case RESOURCE_TYPE::UI_ATLAS:
		case RESOURCE_TYPE::PREFAB:
		case RESOURCE_TYPE::MARKDOWN:
		case RESOURCE_TYPE::PLAIN_TEXT:
		case RESOURCE_TYPE::JSON_DOCUMENT:
			toReturn = new Resource(uuid, type);
			break;
		default:
			toReturn = new Resource(uuid, RESOURCE_TYPE::UNKNOWN);
			break;
	}

	if (toReturn != nullptr)
	{
		toReturn->SetAssetsFile(assetsPath);
	}

	return toReturn;
}

Resource* ResourceProperties::LoadResource(const std::string uid)
{
	if (resources.count(uid) == 0)
	{
		return nullptr;
	}

	Resource* toReturn = resources[uid];

	if (toReturn == nullptr)
	{
		return nullptr;
	}

	if (toReturn->GetRC() == 0)
	{
		LoadFileIntoResource(toReturn);
	}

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

ModuleResources::ModuleResources(Application* app, bool startEnabled) : Module(app, startEnabled)
{
	name = "Resources";
}

ModuleResources::~ModuleResources()
{
}

bool ModuleResources::Init()
{
	resProps = ResourceProperties::Instance();
	if (app->game || app->Offscreen())
	{
		nlohmann::json database = nlohmann::json::parse(GameFiles::Load("ResourceDatabase.json"));
		if (!database.is_object())
			throw std::runtime_error("Invalid resource database.");
		for (const NlohmannUtilities::Item<nlohmann::json>& idEntry : database.items())
		{
			const std::string& id = idEntry.key();
			nlohmann::json& item = idEntry.value();
			Resource* resource = resProps->CreateResource("", item.at("type").get<RESOURCE_TYPE>(), id);
			resource->SetProjectFile(item.at("path"));
			if (item.contains("primitive"))
				resource->SetAssetsFile("Packages/Primitives/" + item.at("primitive").get<std::string>());
			resource->SetName(item.at("name"));
			resource->SetVersion(item.at("version"));
			if (resource->GetType() == RESOURCE_TYPE::AUDIO_CLIP && item.contains("audio"))
				static_cast<ResourceAudioClip*>(resource)->settings.update(item.at("audio"));
			if (resource->GetType() == RESOURCE_TYPE::MESH)
			{
				static_cast<ResourceMesh*>(resource)->modelUuid = item.at("model");
			}
			if (resource->GetType() == RESOURCE_TYPE::MODEL && item.contains("clips"))
			{
				static_cast<ResourceModel*>(resource)->SetClipEdits(item.at("clips"));
			}
			if (resource->GetType() == RESOURCE_TYPE::SHADER)
			{
				static_cast<ResourceShader*>(resource)->binaryFormat = ShaderManager::VulkanFormat;
			}
			if (resource->GetType() == RESOURCE_TYPE::TEXTURE)
			{
				ResourceTexture* texture = static_cast<ResourceTexture*>(resource);
				texture->linear = item.value("linear", false);
				texture->nearest = item.value("nearest", false);
				texture->sampling = ResourceTexture::ReadSampler(item);
				texture->mipmaps = item.value("mipmaps", false);
				texture->compressed = item.value("compressed", false);
				if (item.contains("sprites"))
					texture->sprites = item.at("sprites");
			}
			resProps->resources.emplace(id, resource);
		}
		Resource::NotifyChanged();
		return true;
	}
	fsProps = FileSystemProperties::Instance();

	resProps->requestFullFolderFileCheck = true;

	return true;
}

bool ModuleResources::CleanUp()
{
	// Parent metadata refers to mesh resources. Serialize before releasing any child.
	bool saved = true;
	ShaderGlobals::Clear();
	for (std::pair<const std::string, Resource*>& idEntry : resProps->resources)
	{
		Resource*& resource = idEntry.second;
		if (CameraAsset* camera = dynamic_cast<CameraAsset*>(resource))
			camera->CleanInstance();
	}
	if (app->SaveOnExit())
	{
		for (std::pair<const std::string, Resource*>& idEntry : resProps->resources)
		{
			const std::string& id = idEntry.first;
			Resource*& resource = idEntry.second;
			try
			{
				if (resource)
					resource->Save();
			}
			catch (const std::exception& e)
			{
				fprintf(stderr, "Metadata save %s failed: %s\n", id.c_str(), e.what());
				saved = false;
			}
		}
	}
	for (const std::pair<const std::string, Resource*>& res : resProps->resources)
	{
		if (res.second != nullptr)
		{
			res.second->CleanInstance();
			RELEASE(resProps->resources[res.first]);
		}
	}
	resProps->resources.clear();

	ResourceProperties::Delete();
	resProps = nullptr;
	ShaderManager::Shutdown();
	return saved;
}

UpdateStatus ModuleResources::PreUpdate()
{
	if (app->game || app->Offscreen())
		return UPDATE_CONTINUE;
	// Checks if all the files on the current folder have a meta and creates/loads Resources.
	if (resProps->requestFolderFileCheck)
	{
		FolderFileCheck(fsProps->currentFolder);
		resProps->requestFolderFileCheck = false;
	}

	if (resProps->requestFullFolderFileCheck)
	{
		for (const std::unique_ptr<ProjectFolder>& root : fsProps->Roots())
		{
			FolderFileCheck(root.get(), true);
		}
		resProps->requestFullFolderFileCheck = false;
	}

	// Delete Plan delete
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

void ModuleResources::ImportFile(Resource* resource)
{
	switch (resource->GetType())
	{
		case RESOURCE_TYPE::AUDIO_CLIP:
		{
			ResourceAudioClip* clip = static_cast<ResourceAudioClip*>(resource);
			Audio::ClipInfo info = Audio::Inspect(clip->GetAssetsFile());
			clip->settings["seconds"] = info.seconds;
			clip->settings["channels"] = info.channels;
			clip->settings["rate"] = info.rate;
			std::error_code error;
			uint64_t size =
				std::filesystem::file_size(std::filesystem::path(reinterpret_cast<const char8_t*>(clip->GetAssetsFile().c_str())), error);
			if (!error)
				clip->settings["bytes"] = size;
		}
			[[fallthrough]];
		case RESOURCE_TYPE::ANIMATION_DATA:
		case RESOURCE_TYPE::AUDIO_PLAYLIST:
		case RESOURCE_TYPE::SCENE:
		case RESOURCE_TYPE::UI_STYLE:
		case RESOURCE_TYPE::UI_THEME:
		case RESOURCE_TYPE::UI_ANIMATION:
		case RESOURCE_TYPE::UI_FONT:
		case RESOURCE_TYPE::UI_ATLAS:
		case RESOURCE_TYPE::PREFAB:
			resource->SetName(ProjectManager::GetFilename(resource->GetAssetsFile()));
			resource->SetVersion("1");
			break;
		case RESOURCE_TYPE::LIGHTING:
		case RESOURCE_TYPE::RENDER_PROFILE:
		case RESOURCE_TYPE::SKYBOX:
		case RESOURCE_TYPE::RENDER_TEXTURE:
			static_cast<CameraAsset*>(resource)->Import();
			break;
		case RESOURCE_TYPE::TEXTURE:
			TextureImporter::ImportToProject((ResourceTexture*)resource);
			break;
		case RESOURCE_TYPE::MODEL:
			importModel(static_cast<ResourceModel*>(resource));
			break;
		case RESOURCE_TYPE::SHADER:
			ShaderManager::ImportToProject((ResourceShader*)resource);
			break;
		case RESOURCE_TYPE::MATERIAL:
			ResourceMaterial* aux = (ResourceMaterial*)resource;
			aux->ImportToProject();
			break;
	}

	resource->Save();
}

static void ForgetScan(ProjectFolder& folder)
{
	folder.scanned = false;
	for (ProjectFolder* child : folder.children)
		ForgetScan(*child);
}

void ModuleResources::RefreshPackage(ProjectFolder* package)
{
	// A folder that was scanned before can hold new files.
	ForgetScan(*package);
	ProjectManager::FolderSystemUpdate(package, true);
	FolderFileCheck(package, true);
}

void ModuleResources::FolderFileCheck(ProjectFolder* folder, bool fullCheck)
{
	for (int i = 0; i < folder->projectItem.size(); ++i)
	{
		if (folder->projectItem[i]->resUuid.empty())
		{
			// Package sources are documents. The shader registry owns their compiled programs.
			if (folder->projectItem[i]->path.starts_with(RenderingPackage::root))
				continue;
			// Script metadata and file operations are owned by the editor's document service.
			const RESOURCE_TYPE type = GetResourceType(folder->projectItem[i]->extension);
			if (type == RESOURCE_TYPE::SCRIPT)
				continue;
			Resource* res = resProps->CreateResource(folder->projectItem[i]->path, type);
			// Check for meta, if it doesn't has meta file, create it.
			if (!folder->projectItem[i]->hasMeta)
			{
				folder->projectItem[i]->hasMeta = true;
			}
			else
			{
				// Load meta file
				res->Load();
				// A model importer can register generated materials and maps before the folder scan.
				if (type == RESOURCE_TYPE::MATERIAL || type == RESOURCE_TYPE::TEXTURE)
				{
					std::map<std::string, Resource*>::iterator it = resProps->resources.find(res->GetUUID());
					if (it != resProps->resources.end() && it->second && it->second->GetType() == type &&
						it->second->GetAssetsFile() == res->GetAssetsFile())
					{
						folder->projectItem[i]->resUuid = res->GetUUID();
						delete res;
						continue;
					}
				}
			}

			// Import the file if the meta doesn't have a direction to the project file or the project file can't be found.
			const bool oldShader =
				res->GetType() == RESOURCE_TYPE::SHADER && !ShaderManager::CurrentFormat(static_cast<ResourceShader*>(res)->binaryFormat);
			bool missingMesh = false;
			if (ResourceModel* model = dynamic_cast<ResourceModel*>(res))
			{
				for (ResourceMesh* mesh : model->meshes)
				{
					if (mesh->GetProjectFile().empty() || !ProjectManager::Exists(mesh->GetProjectFile()))
					{
						missingMesh = true;
						break;
					}
				}
			}
			if (oldShader || missingMesh || res->GetProjectFile().empty() || !ProjectManager::Exists(res->GetProjectFile()))
			{
				res->CleanInstance();
				ImportFile(res); // Imports to project
			}

			resProps->resources[res->GetUUID()] = res;
			Resource::NotifyChanged();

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

RESOURCE_TYPE ModuleResources::GetResourceType(const std::string& extension)
{
	const auto is = [&](const char* ext)
	{
		return _stricmp(extension.c_str(), ext) == 0;
	};
	if (is("ogg") || is("wav") || is("mp3") || is("flac"))
		return RESOURCE_TYPE::AUDIO_CLIP;
	if (is("animator") || is("lsanim") || is("motion") || is("bonemask") || is("retarget") || is("timeline") || is("skeleton"))
		return RESOURCE_TYPE::ANIMATION_DATA;
	if (is("playlist"))
		return RESOURCE_TYPE::AUDIO_PLAYLIST;
	if (is("lssui"))
		return RESOURCE_TYPE::UI_STYLE;
	if (is("uitheme"))
		return RESOURCE_TYPE::UI_THEME;
	if (is("uianim"))
		return RESOURCE_TYPE::UI_ANIMATION;
	if (is("ttf"))
		return RESOURCE_TYPE::UI_FONT;
	if (is("otf"))
		return RESOURCE_TYPE::UI_FONT;
	if (is("spriteatlas"))
		return RESOURCE_TYPE::UI_ATLAS;
	if (is("json"))
		return RESOURCE_TYPE::JSON_DOCUMENT;
	if (is("txt") || is("hlsl") || is("hlsli"))
		return RESOURCE_TYPE::PLAIN_TEXT;
	if (is("md") || is("markdown"))
		return RESOURCE_TYPE::MARKDOWN;
	if (is("cs"))
		return RESOURCE_TYPE::SCRIPT;
	if (is("prefab"))
		return RESOURCE_TYPE::PREFAB;
	if (is("skybox"))
		return RESOURCE_TYPE::SKYBOX;
	if (is("lighting"))
		return RESOURCE_TYPE::LIGHTING;
	if (is("renderprofile"))
		return RESOURCE_TYPE::RENDER_PROFILE;
	if (is("rendertexture"))
		return RESOURCE_TYPE::RENDER_TEXTURE;
	if (is("material") || is("mat"))
		return RESOURCE_TYPE::MATERIAL;
	if (is("shader") || is("lss"))
		return RESOURCE_TYPE::SHADER;
	if (is("fbx") || is("dae") || is("glb") || is("gltf"))
		return RESOURCE_TYPE::MODEL;
	if (is("dds") || is("png") || is("tga") || is("hdr"))
		return RESOURCE_TYPE::TEXTURE;
	if (is("mh"))
		return RESOURCE_TYPE::MESH;
	if (is("sc"))
		return RESOURCE_TYPE::SCENE;
	return RESOURCE_TYPE::UNKNOWN;
}
