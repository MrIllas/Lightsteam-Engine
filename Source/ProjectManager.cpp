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
		throw std::runtime_error("Cannot initialize the project filesystem.");
	if (PHYSFS_setWriteDir(".") == 0)
		LOG(LOG_TYPE::NONE, "File System error while creating write dir: %s\n", PHYSFS_getLastError());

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

	aux = PROJECT_SCENES;
	CreateDir(aux);

	aux = PROJECT_SHADERS;
	CreateDir(aux);
}

void ProjectManager::FolderSystemUpdate(ProjectFolder* folder, bool recursive)
{
	char** entries = PHYSFS_enumerateFiles(folder->path.c_str());
	if (!entries) return;

	std::unordered_set<std::string> known;
	for (const auto* child : folder->children) known.insert(child->name);
	for (const auto* file : folder->projectItem) known.insert(file->name);
	for (char** entry = entries; *entry; ++entry)
	{
		const char* name = *entry;
		if (known.contains(name)) continue;
		const std::string path = folder->path + "/" + name;
		if (IsDirectory(path))
		{
			ProjectFolder* dir = new ProjectFolder(path, name, folder);
			folder->children.emplace_back(dir);
			continue;
		}

		// Only the filename contributes an extension, even in dotted folders.
		const char* dot = std::strrchr(name, '.');
		const char* extension = dot ? dot + 1 : "";
		if (_stricmp(extension, "meta") == 0) continue;
		folder->projectItem.emplace_back(new ProjectItem(path, name, extension, Exists(path + ".meta")));
	}
	PHYSFS_freeList(entries);
	folder->scanned = true;

	// Startup also needs the files in the first level of asset folders.
	if (recursive)
		for (auto* child : folder->children)
			if (!child->scanned) FolderSystemUpdate(child);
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
    if (Ember::vaultPath(dir)) return false;
    if (IsDirectory(dir))
        return false;

    return PHYSFS_mkdir(dir.c_str()) != 0;
}

bool ProjectManager::RemoveFile(std::string filePath)
{
    if (Ember::vaultPath(filePath)) return false;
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
	if (pos != std::string::npos) toReturn = toReturn.substr(pos + 1);

	pos = toReturn.find_last_of("\\");
	if (pos != std::string::npos) toReturn = toReturn.substr(pos + 1);

	if (!extension)
	{
		pos = toReturn.find_last_of(".");
		if (pos != std::string::npos) toReturn = toReturn.erase(pos);
	}

	return toReturn;
}

bool ProjectManager::AddPath(std::string path)
{
    if (Ember::vaultPath(path)) return false;
	if (PHYSFS_mount(path.c_str(), nullptr, 1) == 0)
	{
		LOG(LOG_TYPE::ERRO, "File System error while adding a path: %s", PHYSFS_getLastError());
	}
	else return true;

	return false;
}

std::string ProjectManager::NormalizePath(std::string path)
{
	for (int i = 0; i < path.size(); ++i)
	{
		if (path[i] == '\\')
			path[i] = '/';
	}
	return path;
}

std::string ProjectManager::UnNormalizePath(std::string path)
{
	for (int i = 0; i < path.size(); ++i)
	{
		if (path[i] == '/')
			path[i] = '\\';
	}
	return path;
}

uint ProjectManager::Load(std::string filePath, char** buffer)
{
    if (Ember::vaultPath(filePath)) return 0;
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
		toReturn = (uint) PHYSFS_readBytes(fsFile, *buffer, size);

		if (toReturn != size)
		{
			LOG(LOG_TYPE::ERRO, "File System error while reading from file '%s': %s", filePath.c_str(), PHYSFS_getLastError());
			RELEASE_ARRAY(*buffer);
			PHYSFS_close(fsFile);
			return 0;
		}
		else
		{
			//Adding end of file at the end of the buffer. Loading a shader file does not add this for some reason
			(*buffer)[size] = '\0';
		}
	}

	if (PHYSFS_close(fsFile) == 0)
	{
		LOG(LOG_TYPE::ERRO, "File System error while closing from file '%s': %s", filePath.c_str(), PHYSFS_getLastError());
	}

	return toReturn;
}

uint ProjectManager::Save(std::string filePath, char* data, uint size, bool append)
{
    if (Ember::vaultPath(filePath)) return 0;
	uint toReturn = 0;

	bool exists = Exists(filePath);

	PHYSFS_file* handler = nullptr;
	if (append) handler = PHYSFS_openAppend(filePath.c_str());
	else handler = PHYSFS_openWrite(filePath.c_str());

	if (handler == nullptr)
	{
		LOG(LOG_TYPE::ERRO, "FILE SYSTEM: Could not open file '%s' to write. ERROR: %s", filePath.data(), PHYSFS_getLastError());
		return toReturn;
	}

	if (size == 0) size = strlen(data);
	toReturn = PHYSFS_writeBytes(handler, data, size);

	//Logging
	if (toReturn == size)
	{
		if (exists)
		{
			if (append)
			{
				LOG(LOG_TYPE::SUCCESS, "FILE SYSTEM: Append %u bytes to file '%s'", toReturn, filePath.data());
			}
			else
			{
				LOG(LOG_TYPE::ATTENTION, "FILE SYSTEM: File '%s' overwritten with %u bytes", filePath.data(), toReturn);
			}
		}
		else
		{
			LOG(LOG_TYPE::SUCCESS, "FILE SYSTEM: New file '%s' created with %u bytes", filePath.data(), toReturn);
		}
	}
	else
	{
		LOG(LOG_TYPE::ERRO, "FILE SYSTEM: Could not write to file '%s'. ERROR: %s", filePath.data(), PHYSFS_getLastError());
	}

	//Close fileSystem
	if (PHYSFS_close(handler) == 0)
	{
		LOG(LOG_TYPE::ERRO, "File System error while closing from file '%s': %s", filePath.c_str(), PHYSFS_getLastError());
	}

	GetFilename(filePath);

	return toReturn;
}

uint ProjectManager::Copy(std::string filePath, std::string dir)
{
    if (Ember::vaultPath(filePath) || Ember::vaultPath(dir)) return 0;
	uint size = 0;
	std::string saveDir = dir;
	saveDir += "/";

	//Copy name to new direction
	size_t pos = NormalizePath(filePath).find_last_of("/");
	if (pos != std::string::npos)
		saveDir += filePath.substr(pos + 1);

	char* buffer = nullptr;
	//Load(NormalizePath(filePath), &buffer);

	std::FILE* handler;
	fopen_s(&handler, filePath.c_str(), "rb");

	if (handler != nullptr)
	{
		fseek(handler, 0, SEEK_END);
		size = ftell(handler);
		rewind(handler);

		char* buffer = new char[size];
		size = fread(buffer, 1, size, handler);

		if (size > 0)
		{
			Save(saveDir, buffer, size);
		}


		RELEASE_ARRAY(buffer);
		fclose(handler);
	}

	return size;
}

void ProjectManager::SaveJSON(std::string filePath, std::string jsonDump)
{
    if (Ember::vaultPath(filePath)) return;
    // Keep the old file intact if the volume is read-only or the write is short.
    const std::string temp = filePath + "." + LS_UUID::Generate() + ".tmp";
    auto file = PHYSFS_openWrite(temp.c_str());
    if (!file) {
        LOG(LOG_TYPE::ERRO, "Cannot stage %s: %s", filePath.c_str(), PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode()));
        return;
    }
    const auto written = PHYSFS_writeBytes(file, jsonDump.data(), jsonDump.size());
    const bool closed = PHYSFS_close(file) != 0;
    if (closed && written == static_cast<PHYSFS_sint64>(jsonDump.size())) {
        std::error_code ec;
        const auto dir = std::filesystem::path(reinterpret_cast<const char8_t*>(PHYSFS_getWriteDir()));
        const auto absolute = [&](const std::string& path) {
            return dir / std::filesystem::path(reinterpret_cast<const char8_t*>(path.c_str())).relative_path();
        };
        std::filesystem::rename(absolute(temp), absolute(filePath), ec);
        if (!ec) return;
        LOG(LOG_TYPE::ERRO, "Cannot replace %s: %s", filePath.c_str(), ec.message().c_str());
    } else {
        LOG(LOG_TYPE::ERRO, "Incomplete write for %s", filePath.c_str());
    }
    PHYSFS_delete(temp.c_str());
}

std::string ProjectManager::LoadJSON(std::string filePath)
{
    if (Ember::vaultPath(filePath)) return {};
	std::string toReturn = "";
	char* buffer = nullptr;
	PHYSFS_file* fsFile = PHYSFS_openRead(filePath.c_str());

	if (fsFile == nullptr)
	{
		LOG(LOG_TYPE::ERRO, "File System error while opening file %s: %s\n", filePath.c_str(), PHYSFS_getLastError());
		return toReturn;
	}
	
	PHYSFS_sint64 size = PHYSFS_fileLength(fsFile);
	buffer = new char[size + 1];

	uint what = PHYSFS_readBytes(fsFile, buffer, size);
	(buffer)[size] = '\0';
	toReturn = buffer;

	LOG(LOG_TYPE::ATTENTION, "Bytes-> %i this-> %s", what, toReturn.c_str());
	if (PHYSFS_close(fsFile) == 0)
	{
		LOG(LOG_TYPE::ERRO, "File System error while closing from file '%s': %s", filePath.c_str(), PHYSFS_getLastError());
	}

	return toReturn;
}
