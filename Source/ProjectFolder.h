#pragma once

#include "Globals.h"

#include <string>
#include <vector>

namespace FolderAccess
{
	constexpr unsigned None = 0;
	constexpr unsigned UserRead = 1;
	constexpr unsigned UserWrite = 2;
	constexpr unsigned AIRead = 4;
	constexpr unsigned AIWrite = 8;
	constexpr unsigned All = UserRead | UserWrite | AIRead | AIWrite;
	constexpr unsigned ReadOnly = UserRead | AIRead;
	constexpr unsigned UserOnly = UserRead | UserWrite;
}

struct LibraryRoot
{
	std::string name;
	std::string path;
	unsigned access = FolderAccess::All;
};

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
	ProjectFolder(std::string path, std::string name, ProjectFolder* parent, unsigned access);
	~ProjectFolder();

	std::string path;
	std::string name;
	ProjectFolder* parent; // Null for Library roots.
	unsigned access = FolderAccess::All;
	bool CanUserRead() const;
	bool CanUserWrite() const;
	bool CanAIRead() const;
	bool CanAIWrite() const;
	bool ReadOnly() const;
	bool scanned = false;

	std::vector<ProjectFolder*> children;

	std::vector<ProjectItem*> projectItem; // Contains all files


public:
	void CleanUp();

	bool ContainsPath(std::string path);

	ProjectItem* GetFile(std::string path);
};
