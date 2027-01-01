#pragma once
#include "Globals.h"

#include <string>

#define PROJECT_ROOT "Project"
#define PROJECT_MESHES "Project/Meshes"
#define PROJECT_MODELS "Project/Models"
#define PROJECT_MATERIALS "Project/Materials"
#define PROJECT_TEXTURES "Project/Textures"
#define PROJECT_SHADERS "Project/Shaders"

class ProjectFolder;

namespace ProjectManager
{
	void Init(ProjectFolder& root);
	void CleanUp();

	void GenerateProject();

	bool Exists(std::string file);
	bool IsDirectory(std::string dir);
	bool CreateDir(const std::string& dir);
	bool RemoveFile(std::string filePath);
	std::string GetFilename(std::string file, bool extension = false);

	bool AddPath(std::string path);
	unsigned int Load(std::string filePath, char** buffer);

	void SaveJSON(std::string filePath, std::string jsonDump);
	void FolderSystemUpdate(ProjectFolder* folder, bool recursive = false);
};
