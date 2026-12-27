#pragma once
#include "Module.h"

#include "Resource.h"

#include <map>
#include <vector>

class ResourceModel;
class ProjectFolder;
struct FileSystemProperties;

struct ResourceProperties
{
	ResourceProperties();

	static ResourceProperties* Instance();

	static void Delete();

	Resource* CreateResource(std::string assetsPath, RESOURCE_TYPE type, std::string uuid = "NULL");
	Resource* LoadResource(const std::string uid);

	// ImGui copies payload bytes. Resolve the UUID at drop time instead of
	// copying a ProjectItem containing owning strings into the payload.
	template<class T>
	T* Find(const char* uuid) const
	{
		auto found = resources.find(uuid);
		return found == resources.end() ? nullptr : dynamic_cast<T*>(found->second);
	}

	void LoadFileIntoResource(Resource* resource);

	template<class T>
	std::vector<T*> GetResourcePool(RESOURCE_TYPE type)
	{
		std::vector<T*> toReturn;

		for (auto const& res : resources)
		{
			if (res.second->GetType() == type)
			{
				T* aux = (T*)resources.at(res.first);

				toReturn.emplace_back(aux);
			}
		}

		return toReturn;
	}


private:
	static ResourceProperties* instance;

public:
	std::map<std::string, Resource*> resources;
	std::vector<Resource*> planDeleteLib;

	bool requestFolderFileCheck = false;
	bool requestFullFolderFileCheck = false;
};

class ModuleResources : public Module
{
	friend class ProjectHistory;
	friend struct EmberEditor;

public:
	ModuleResources(Application* app, bool startEnabled = true);
	~ModuleResources();

	bool Init() override;
	bool Start() override;

	bool CleanUp() override;

	UpdateStatus PreUpdate();
	UpdateStatus Update();
	UpdateStatus PostUpdate();

	void UnloadResource(Resource* resource);
	void RefreshPackage(ProjectFolder* package);
	void (*importModel)(ResourceModel*) = nullptr;
	static RESOURCE_TYPE GetResourceType(const std::string& extension);

public:
	static std::map<std::string, Resource*> resources;
	std::vector<Resource*> planDeleteLib;

	bool requestFolderFileCheck = false;
	bool requestFullFolderFileCheck = false;

private:
	void ImportFile(Resource* resource);
	void FolderFileCheck(ProjectFolder* folder, bool fullCheck = false);

	void LoadEngineResources();

private:
	ResourceProperties* resProps = nullptr;
	FileSystemProperties* fsProps = nullptr;
};
