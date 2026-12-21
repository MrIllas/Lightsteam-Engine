#pragma once
#include "Window.h"

struct FileSystemProperties;
struct SceneProperties;
struct ResourceProperties;
class ProjectFolder;
struct ProjectItem;

typedef unsigned int uint;

struct NewFileData
{
	NewFileData(){};
	NewFileData(std::string placeHolderName, std::string extension, std::string buffer)
	{
		this->placeHolderName = placeHolderName;
		this->extension = extension;
		this->buffer = buffer;
		openPopUp = true;
	}

	std::string placeHolderName;
	std::string extension;
	std::string buffer;
	bool openPopUp = false;
};

class WindowProject : public Window
{
public:
	WindowProject(bool enabled = false);
	~WindowProject();

	void Start();
	
	void Update();
	
private:
	void Hierarchy();
	void BoxView();

	void ExecuteItemActive(ProjectItem* item, float cellSize);

	int RightClickMenuContextItem(ProjectItem* item);
	int RightClickMenuContextWindow();
	int RightClickMenuContent(ProjectItem* item = nullptr);

	void PopUpFileName();

private:
	float leftWin;
	float rightWin;

	FileSystemProperties* fsIntance = nullptr;
	ResourceProperties* resInstance = nullptr;
	SceneProperties* sInstance = nullptr;
	ProjectFolder* currentFolder = nullptr;

	std::string* package = nullptr;

	NewFileData newFileData;
};
