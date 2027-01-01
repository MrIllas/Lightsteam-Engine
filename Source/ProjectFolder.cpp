#include "ProjectFolder.h"

ProjectItem::ProjectItem(std::string path, std::string name, std::string extension, bool hasMeta)
{
	this->path = path;
	this->name = name;
	this->extension = extension;
	this->hasMeta = hasMeta;

	// Get crude path (Path without name)
	size_t pos = path.find_last_of("/");
	if (pos != std::string::npos)
	{
		crudePath = path.erase(pos + 1);
	}
}

std::string ProjectItem::GetMeta() const
{
	std::string toReturn = path;
	return toReturn += ".meta";
}

ProjectFolder::ProjectFolder(std::string path, std::string name, ProjectFolder* parent, unsigned access)
	: path(std::move(path)), name(std::move(name)), parent(parent), access(access)
{
}

ProjectFolder::~ProjectFolder()
{
	CleanUp();
}

bool ProjectFolder::CanUserRead() const
{
	return (access & FolderAccess::UserRead) != 0;
}

bool ProjectFolder::CanUserWrite() const
{
	return (access & FolderAccess::UserWrite) != 0;
}

bool ProjectFolder::CanAIRead() const
{
	return (access & FolderAccess::AIRead) != 0;
}

bool ProjectFolder::CanAIWrite() const
{
	return (access & FolderAccess::AIWrite) != 0;
}

bool ProjectFolder::ReadOnly() const
{
	return !CanUserWrite();
}

void ProjectFolder::CleanUp()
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

bool ProjectFolder::ContainsPath(std::string path)
{
	for (int i = 0; i < projectItem.size(); ++i)
	{
		if (projectItem[i]->path == path)
			return true;
	}

	for (int i = 0; i < children.size(); ++i)
	{
		if (children[i]->path == path)
			return true;
	}

	return false;
}

ProjectItem* ProjectFolder::GetFile(std::string path)
{
	for (int i = 0; i < projectItem.size(); ++i)
	{
		if (projectItem[i]->path == path)
			return projectItem[i];
	}

	return nullptr;
}
