#pragma once
#include "Module.h"

#include "Resource.h"

#include <map>
#include <vector>

class ResourceModel;
class LibraryFolder;
struct FileSystemProperties;

struct ResourceProperties
{
	ResourceProperties();

	static ResourceProperties* Instance();

	static void Delete();

	Resource* CreateResource(std::string assetsPath, RESOURCE_TYPE type, std::string uuid = "NULL");
	Resource* LoadResource(const std::string UID);

	void LoadFileIntoResource(Resource* resource);

	template <class T>
	std::vector<T*> GetResourcePool(RESOURCE_TYPE type)
	{
		std::vector<T*> toReturn;

		for (auto const& res : resources)
		{
			if (res.second->GetType() == type)
			{
				T* aux = (T*) resources.at(res.first);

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
public:
	ModuleResources(Application* app, bool start_enabled = true);
	~ModuleResources();

	bool Init() override;
	bool Start() override;

	bool CleanUp() override;

	UpdateStatus PreUpdate();
	UpdateStatus Update();
	UpdateStatus PostUpdate();

	void UnloadResource(Resource* resource);
	void (*importModel)(ResourceModel*) = nullptr;

public:
	static std::map<std::string, Resource*> resources;
	std::vector<Resource*> planDeleteLib;

	bool requestFolderFileCheck = false;
	bool requestFullFolderFileCheck = false;

private:
	void ImportFile(Resource* resource);
	void FolderFileCheck(LibraryFolder* folder, bool fullCheck = false);

	RESOURCE_TYPE GetResourceType(std::string extension);

	void LoadEngineResources();

private:
	ResourceProperties* resProps = nullptr;
	FileSystemProperties* fsProps = nullptr;
};

