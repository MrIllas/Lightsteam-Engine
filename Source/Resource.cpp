#include "Resource.h"

uint64_t Resource::changes = 1;

Resource::Resource(std::string uuid, RESOURCE_TYPE type) : serial(++changes)
{
	this->uuid = uuid;
	this->type = type;
}

Resource::~Resource()
{
	CleanInstance();
	NotifyChanged();
}

RESOURCE_TYPE Resource::GetType() const
{
	return this->type;
}

std::string Resource::GetUUID() const
{
	return this->uuid;
}

bool Resource::LoadToMemory()
{

	return false;
}

void Resource::CleanInstance()
{
}

nlohmann::JsonData Resource::SaveUnique(nlohmann::JsonData data)
{

	return data;
}

void Resource::LoadUnique(nlohmann::JsonData data)
{
}

void Resource::Save()
{
	if (type == RESOURCE_TYPE::MESH)
		return;

	nlohmann::JsonData data;
	std::string savePath = assetsFile;
	savePath += ".meta";

	data.SetString("Asset Filepath", this->assetsFile);
	data.SetString("Project Filepath", this->projectFile);
	data.SetString("UUID", this->uuid);
	data.SetString("Name", this->name);
	data.SetString("Version", this->version);
	data.SetInt("Type", (int)this->type);

	ProjectManager::SaveJSON(savePath, SaveUnique(data).data.dump(4));
}

/// <summary>
/// Returns false if the file doesn't exists.
/// </summary>
/// <param name="path"></param>
/// <returns></returns>
bool Resource::Load()
{
	std::string metaPath = assetsFile;
	metaPath += ".meta";

	nlohmann::JsonData data;

	char* buffer = nullptr;
	uint size = ProjectManager::Load(metaPath, &buffer);

	if (buffer == nullptr)
		return false;

	data.data = nlohmann::ordered_json::parse(buffer, buffer + size);

	// Load vars
	assetsFile = data.GetString("Asset Filepath");
	projectFile = data.GetString("Project Filepath");
	uuid = data.GetString("UUID");
	name = data.GetString("Name");
	version = data.GetString("Version");
	// Older projects stored documents as UNKNOWN. Keep the original UUID.
	if (!IsEditorDocument(type) && type != RESOURCE_TYPE::AUDIO_CLIP && type != RESOURCE_TYPE::AUDIO_PLAYLIST)
		type = (RESOURCE_TYPE)data.GetInt("Type");

	LoadUnique(data);

	RELEASE_ARRAY(buffer);

	return true;
}

void Resource::DecreaseRC()
{
	--referenceCount;

	if (referenceCount < 1)
		CleanInstance();
}

std::string Resource::GetAssetsFile() const
{
	return assetsFile;
}

void Resource::SetAssetsFile(std::string path)
{
	assetsFile = path;
}

std::string Resource::GetProjectFile() const
{
	return projectFile;
}

void Resource::SetProjectFile(std::string path)
{
	projectFile = path;
}

void Resource::IncreaseRC()
{
	++referenceCount;
}

uint Resource::GetRC()
{
	return referenceCount;
}

std::string Resource::GetName()
{
	return name;
}

void Resource::SetName(std::string value)
{
	this->name = value;
}

std::string Resource::GetVersion()
{
	return version;
}

void Resource::SetVersion(std::string version)
{
	this->version = version;
}

void Resource::PlanDelete()
{
}

uint64_t Resource::Changes()
{
	return changes;
}

void Resource::NotifyChanged()
{
	++changes;
}
