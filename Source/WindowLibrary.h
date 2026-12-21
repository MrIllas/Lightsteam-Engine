#pragma once
#include "Window.h"

struct FileSystemProperties;
struct SceneProperties;
struct ResourceProperties;
class LibraryFolder;
struct LibraryItem;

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

class WindowLibrary : public Window
{
public:
	WindowLibrary(bool enabled = false);
	~WindowLibrary();

	void Start();
	
	void Update();
	
private:
	void Hierarchy();
	void BoxView();

	void ExecuteItemActive(LibraryItem* item, float cellSize);

	int RightClickMenuContextItem(LibraryItem* item);
	int RightClickMenuContextWindow();
	int RightClickMenuContent(LibraryItem* item = nullptr);

	void PopUpFileName();

private:
	float leftWin;
	float rightWin;

	FileSystemProperties* fsIntance = nullptr;
	ResourceProperties* resInstance = nullptr;
	SceneProperties* sInstance = nullptr;
	LibraryFolder* currentFolder = nullptr;

	std::string* package = nullptr;

	NewFileData newFileData;

	uint iconFbx = 0;
	uint iconObj = 0;
	uint iconBack = 0;
	uint iconFolder = 0;
	uint iconJpg = 0;
	uint iconPng = 0;
	uint iconMaterial = 0;
	uint iconShader = 0;
};
