#pragma once

#include "Globals.h"

#include <string>
#include <vector>

struct ProjectItem
{
public:
	ProjectItem(std::string path, std::string name, std::string extension, bool hasMeta);
	bool hasMeta = false;
	std::string resUuid = "";
	std::string path;
	std::string crudePath;
	std::string name;
	std::string extension;
	bool active = false;

	std::string GetMeta() const;
};

class ProjectFolder
{
public:
	ProjectFolder(std::string path, std::string name, ProjectFolder* parent);
	~ProjectFolder();

	std::string path;
	std::string name;
	ProjectFolder* parent; // Null for Library roots.
	bool ReadOnly() const { return parent ? parent->ReadOnly() : path == "Packages"; }
	bool scanned = false;

	std::vector<ProjectFolder*> children;

	std::vector<ProjectItem*> projectItem; // Contains all files


public:
	void CleanUp();

	bool ContainsPath(std::string path);

	ProjectItem* GetFile(std::string path);
};
