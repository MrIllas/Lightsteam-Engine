#pragma once

#include "Globals.h"

#include <string>
#include <vector>

struct ProjectItem
{
public:
	ProjectItem(std::string path, std::string name, std::string extension, bool hasMeta)
	{
		this->path = path;
		this->name = name;
		this->extension = extension;
		this->hasMeta = hasMeta;
		
		//Get crude path (Path without name)
		size_t pos = path.find_last_of("/");
		if (pos != std::string::npos)
			crudePath = path.erase(pos + 1);
	}
	bool hasMeta = false;
	std::string resUuid = "";
	std::string path;
	std::string crudePath;
	std::string name;
	std::string extension;
	bool active = false;

	std::string GetMeta() const 
	{
		std::string toReturn = path;
		return toReturn += ".meta";
	}
};

class ProjectFolder
{
public:
	ProjectFolder(std::string path, std::string name, ProjectFolder* parent)
	{
		this->path = path;
		this->name = name;
		this->parent = parent;
	}
	~ProjectFolder()
	{
		CleanUp();
	}

	std::string path;
	std::string name;
	ProjectFolder* parent; // Null for Library roots.
	bool ReadOnly() const { return parent ? parent->ReadOnly() : path == "Packages"; }
	bool scanned = false;

	std::vector<ProjectFolder*> children;

	std::vector<ProjectItem*> projectItem; //Contains all files


public:
	void CleanUp()
	{
		for (int i = 0; i < children.size(); ++i)
		{
			RELEASE(children[i]);
		}
		children.clear();

		for (int i = 0; i < projectItem.size(); ++i)
		{
			RELEASE(projectItem[i]);
		}
		projectItem.clear();
	}

	bool ContainsPath(std::string path)
	{
		for (int i = 0; i < projectItem.size(); ++i)
		{
			if (projectItem[i]->path == path) return true;
		}

		for (int i = 0; i < children.size(); ++i)
		{
			if (children[i]->path == path) return true;
		}

		return false;
	}

	ProjectItem* GetFile(std::string path)
	{
		for (int i = 0; i < projectItem.size(); ++i)
		{
			if (projectItem[i]->path == path) return projectItem[i];
		}

		return nullptr;
	}
};
