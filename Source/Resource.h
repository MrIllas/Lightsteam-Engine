#pragma once
#include "ProjectManager.h"

#include "Tools/NlohmannUtilities.h"
enum class RESOURCE_TYPE
{
	TEXTURE,
	MESH,
	MODEL,
	SCENE,
	SHADER,
	MATERIAL,
	UNKNOWN,
	SCRIPT,
	MARKDOWN,
	PLAIN_TEXT,
	JSON_DOCUMENT,
	PREFAB,
	SKYBOX,
	RENDER_TEXTURE,
	UI_STYLE,
	UI_THEME,
	UI_ANIMATION,
	UI_FONT,
	UI_ATLAS,
	AUDIO_CLIP,
	AUDIO_PLAYLIST,
	ANIMATION_DATA,
	RENDER_PROFILE,
	LIGHTING
};

constexpr bool IsEditorDocument(RESOURCE_TYPE type)
{
	return type == RESOURCE_TYPE::MARKDOWN || type == RESOURCE_TYPE::PLAIN_TEXT || type == RESOURCE_TYPE::JSON_DOCUMENT;
}

class Resource
{
public:
	Resource(std::string uuid, RESOURCE_TYPE type);
	virtual ~Resource();

	RESOURCE_TYPE GetType() const;

	std::string GetUUID() const;

	std::string GetAssetsFile() const;
	void SetAssetsFile(std::string path);
	std::string GetProjectFile() const;
	void SetProjectFile(std::string path);

	virtual bool LoadToMemory();

	void IncreaseRC();
	void DecreaseRC();
	uint GetRC();

	std::string GetName();
	void SetName(std::string value);

	std::string GetVersion();
	void SetVersion(std::string version);

	void Save();
	bool Load();

	// Called by resources when the reference count is 0. Unloads
	virtual void CleanInstance();
	virtual void PlanDelete();

	// Lookups by UUID can be cached until this number changes.
	static uint64_t Changes();
	static void NotifyChanged();
	// Tells apart two resources that had the same UUID or address.
	const uint64_t serial;

private:
	static uint64_t changes;

protected:
	virtual nlohmann::JsonData SaveUnique(nlohmann::JsonData data);
	virtual void LoadUnique(nlohmann::JsonData data);

protected:
	std::string uuid;
	std::string name;
	std::string version;
	std::string assetsFile;
	std::string projectFile;

	RESOURCE_TYPE type = RESOURCE_TYPE::UNKNOWN;

	uint referenceCount = 0;
};
