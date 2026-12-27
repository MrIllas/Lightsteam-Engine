#pragma once

#include "Component.h"
#include "Resource.h"

namespace Audio
{
	using Json = nlohmann::ordered_json;
	Json DefaultMixer();
	Json Source();
	Json Player();
	Json ClipSettings();
	Json Playlist();
	Json Effect(const std::string& kind);
	bool IsAudio(int type);
	void Patch(Json& settings, const Json& patch);
	void ValidateMixer(const Json& mixer);
	void ValidatePlaylist(const Json& playlist);
	std::string File(const Resource& resource);
}

class ResourceAudioClip final : public Resource
{
public:
	explicit ResourceAudioClip(const std::string& id);
	Audio::Json settings;

protected:
	nlohmann::JsonData SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
};

class ResourceAudioPlaylist final : public Resource
{
public:
	ResourceAudioPlaylist(const std::string& id, const Audio::Json& data);
	Audio::Json tracks;
};

class ComponentAudio final : public Component
{
public:
	ComponentAudio(GameObject* node, CO_TYPE kind, const std::string& id);
	Audio::Json settings;
	Audio::Json* Find(const std::string& instance);

protected:
	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
};
