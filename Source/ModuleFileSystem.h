#pragma once
#include "Module.h"
#include "ProjectFolder.h"
#include <functional>
#include <memory>
#include <vector>

class TextureImporter;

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

	ProjectFolder* AddRoot(const LibraryRoot& root);
	const std::vector<std::unique_ptr<ProjectFolder>>& Roots() const;
	std::vector<ProjectFolder*> AssetRoots() const; // Every root except the read-only engine Packages.
	ProjectFolder* RootOf(const std::string& path) const;
	unsigned AccessOf(const std::string& path) const; // Inherited folder flags, or None outside the Library.
	bool IsProjectPath(const std::string& path) const;
	bool IsAssetPath(const std::string& path) const;
	bool CanUserRead(const std::string& path) const;
	bool CanUserWrite(const std::string& path) const;
	bool CanAIRead(const std::string& path) const;
	bool CanAIWrite(const std::string& path) const;

private:
	std::vector<std::unique_ptr<ProjectFolder>> roots;
	static std::unique_ptr<FileSystemProperties> instance;
};

class ModuleFileSystem : public Module
{
public:
	ModuleFileSystem(Application* app, bool startEnabled = true);
	~ModuleFileSystem();

	bool Init() override;

	bool CleanUp() override;

	UpdateStatus PreUpdate();
	UpdateStatus Update();
	UpdateStatus PostUpdate();

	void SaveSettingsData(pugi::xml_node& save) override;
	void LoadSettingsData(pugi::xml_node& load) override;

	std::function<void(const std::string&, const std::string&)> onDrop;
	void DragAndDrop(const std::string& path);
	// Adds the Library root declared by a module. Called before the editor starts.
	void RegisterLibraryRoot(const LibraryRoot& root);

public:
	FileSystemProperties* fsProps = nullptr;
	SceneProperties* sProps = nullptr;
	ResourceProperties* resProps = nullptr;

	TextureImporter* textImp = nullptr;
};
