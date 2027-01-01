#include "ProjectManager.h"
#include "EmberPaths.h"

#include "Globals.h"
#include "LSUUID.h"
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <unordered_set>

#include "ProjectFolder.h"

#include "PhysFS/include/physfs.h"

void ProjectManager::Init(ProjectFolder& root)
{
	if (!PHYSFS_init(nullptr))
	{
		throw std::runtime_error("Cannot initialize the project filesystem.");
	}
	if (PHYSFS_setWriteDir(".") == 0)
	{
		LOG(LOG_TYPE::NONE, "File System error while creating write dir: %s\n", PHYSFS_getLastError());
	}

	AddPath(".");
	AddPath("Assets");

	GenerateProject();
	FolderSystemUpdate(&root, true);
}

void ProjectManager::CleanUp()
{
	PHYSFS_deinit();
}

void ProjectManager::GenerateProject()
{
	std::string aux = PROJECT_ROOT;
	CreateDir(aux);

	aux = PROJECT_MESHES;
	CreateDir(aux);

	aux = PROJECT_MATERIALS;
	CreateDir(aux);

	aux = PROJECT_MODELS;
	CreateDir(aux);

	aux = PROJECT_TEXTURES;
	CreateDir(aux);

	aux = PROJECT_SHADERS;
	CreateDir(aux);
}

void ProjectManager::FolderSystemUpdate(ProjectFolder* folder, bool recursive)
{
	char** entries = PHYSFS_enumerateFiles(folder->path.c_str());
	if (!entries)
		return;

	std::unordered_set<std::string> known;
	for (const ProjectFolder* child : folder->children)
	{
		known.insert(child->name);
	}
	for (const ProjectItem* file : folder->projectItem)
	{
		known.insert(file->name);
	}
	for (char** entry = entries; *entry; ++entry)
	{
		const char* name = *entry;
		if (known.contains(name))
			continue;
		const std::string path = folder->path + "/" + name;
		if (IsDirectory(path))
		{
			ProjectFolder* dir = new ProjectFolder(path, name, folder, folder->access);
			folder->children.emplace_back(dir);
			continue;
		}

		// Only the filename contributes an extension, even in dotted folders.
		const char* dot = std::strrchr(name, '.');
		const char* extension = dot ? dot + 1 : "";
		if (_stricmp(extension, "meta") == 0)
			continue;
		folder->projectItem.emplace_back(new ProjectItem(path, name, extension, Exists(path + ".meta")));
	}
	PHYSFS_freeList(entries);
	folder->scanned = true;

	if (recursive)
	{
		for (ProjectFolder* child : folder->children)
		{
			if (!child->scanned)
			{
				FolderSystemUpdate(child, true);
			}
		}
	}
}

bool ProjectManager::Exists(std::string file)
{
	return PHYSFS_exists(file.c_str()) != 0;
}

bool ProjectManager::IsDirectory(std::string dir)
{
	return PHYSFS_isDirectory(dir.c_str()) != 0;
}

bool ProjectManager::CreateDir(const std::string& dir)
{
	if (Ember::VaultPath(dir))
		return false;
	if (IsDirectory(dir))
	{
		return false;
	}

	return PHYSFS_mkdir(dir.c_str()) != 0;
}

bool ProjectManager::RemoveFile(std::string filePath)
{
	if (Ember::VaultPath(filePath))
		return false;
	if (!Exists(filePath))
	{
		LOG(LOG_TYPE::ERRO, "ERROR: Couldn't delete '%s', file not found.", filePath.c_str());
		return false;
	}

	int num = PHYSFS_delete(filePath.c_str());
	LOG(LOG_TYPE::SUCCESS, "SUCCESS: File '%s' deleted. %i", filePath.c_str(), num);
	return num != 0;
}

std::string ProjectManager::GetFilename(std::string file, bool extension)
{
	std::string toReturn = file;

	size_t pos = 0;

	pos = toReturn.find_last_of("//");
	if (pos != std::string::npos)
		toReturn = toReturn.substr(pos + 1);

	pos = toReturn.find_last_of("\\");
	if (pos != std::string::npos)
		toReturn = toReturn.substr(pos + 1);

	if (!extension)
	{
		pos = toReturn.find_last_of(".");
		if (pos != std::string::npos)
			toReturn = toReturn.erase(pos);
	}

	return toReturn;
}

bool ProjectManager::AddPath(std::string path)
{
	if (Ember::VaultPath(path))
		return false;
	if (PHYSFS_mount(path.c_str(), nullptr, 1) == 0)
	{
		LOG(LOG_TYPE::ERRO, "File System error while adding a path: %s", PHYSFS_getLastError());
	}
	else
		return true;

	return false;
}

uint ProjectManager::Load(std::string filePath, char** buffer)
{
	if (Ember::VaultPath(filePath))
		return 0;
	uint toReturn = 0;

	PHYSFS_file* fsFile = PHYSFS_openRead(filePath.c_str());

	if (fsFile == nullptr)
	{
		LOG(LOG_TYPE::ERRO, "File System error while opening file %s: %s\n", filePath.c_str(), PHYSFS_getLastError());
		return toReturn;
	}

	PHYSFS_sint64 size = PHYSFS_fileLength(fsFile);

	if (size > 0 && size <= 0x7fffffff)
	{
		*buffer = new char[size + 1];
		toReturn = (uint)PHYSFS_readBytes(fsFile, *buffer, size);

		if (toReturn != size)
		{
			LOG(LOG_TYPE::ERRO, "File System error while reading from file '%s': %s", filePath.c_str(), PHYSFS_getLastError());
			RELEASE_ARRAY(*buffer);
			PHYSFS_close(fsFile);
			return 0;
		}
		else
		{
			// Adding end of file at the end of the buffer. Loading a shader file does not add this for some reason
			(*buffer)[size] = '\0';
		}
	}

	if (PHYSFS_close(fsFile) == 0)
	{
		LOG(LOG_TYPE::ERRO, "File System error while closing from file '%s': %s", filePath.c_str(), PHYSFS_getLastError());
	}

	return toReturn;
}

void ProjectManager::SaveJSON(std::string filePath, std::string jsonDump)
{
	if (Ember::VaultPath(filePath))
		return;
	// Keep the old file intact if the volume is read-only or the write is short.
	const std::string temp = filePath + "." + LS_UUID::Generate() + ".tmp";
	PHYSFS_File* file = PHYSFS_openWrite(temp.c_str());
	if (!file)
	{
		LOG(LOG_TYPE::ERRO, "Cannot stage %s: %s", filePath.c_str(), PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode()));
		return;
	}
	const int64_t written = PHYSFS_writeBytes(file, jsonDump.data(), jsonDump.size());
	const bool closed = PHYSFS_close(file) != 0;
	if (closed && written == static_cast<PHYSFS_sint64>(jsonDump.size()))
	{
		std::error_code ec;
		const std::filesystem::path dir = std::filesystem::path(reinterpret_cast<const char8_t*>(PHYSFS_getWriteDir()));
		const auto absolute = [&](const std::string& path)
		{
			return dir / std::filesystem::path(reinterpret_cast<const char8_t*>(path.c_str())).relative_path();
		};
		std::filesystem::rename(absolute(temp), absolute(filePath), ec);
		if (!ec)
			return;
		LOG(LOG_TYPE::ERRO, "Cannot replace %s: %s", filePath.c_str(), ec.message().c_str());
	}
	else
	{
		LOG(LOG_TYPE::ERRO, "Incomplete write for %s", filePath.c_str());
	}
	PHYSFS_delete(temp.c_str());
}
