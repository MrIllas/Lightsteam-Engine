#pragma once
#include "Module.h"
#include <functional>

class TextureImporter;
class ProjectFolder;

struct SceneProperties;
struct ResourceProperties;

struct FileSystemProperties
{
public:
	FileSystemProperties();

	static FileSystemProperties* Instance();

	static void Delete();

public:
	ProjectFolder* rootFolder = nullptr;
	ProjectFolder* packagesFolder = nullptr;
	ProjectFolder* currentFolder = nullptr;
private:
	static FileSystemProperties* instance;
};

class ModuleFileSystem : public Module
{
public:
	ModuleFileSystem(Application* app, bool start_enabled = true);
	~ModuleFileSystem();

	bool Init() override;

	bool CleanUp() override;
	
	UpdateStatus PreUpdate();
	UpdateStatus Update();
	UpdateStatus PostUpdate();

	void SaveSettingsData(pugi::xml_node& save) override;
	void LoadSettingsData(pugi::xml_node& load) override;

	std::function<void()> onDrop;
	void DragAndDrop(std::string path);
	
public:
	FileSystemProperties* fsProps = nullptr;
	SceneProperties* sProps = nullptr;
	ResourceProperties* resProps = nullptr;

	TextureImporter* textImp = nullptr;
};

