#include "AudioTypes.h"
#include "Tools/NlohmannUtilities.h"
#include "LSUUID.h"
#include <map>
#include <set>

using Audio::Json;

Json Audio::DefaultMixer()
{
	Json groups = Json::array();
	for (std::string name : {"Master", "Music", "SFX", "UI", "Ambience", "Voice"})
	{
		groups.push_back({{"id", name}, {"name", name}, {"parent", name == "Master" ? "" : "Master"}, {"volume", 1.f}, {"mute", false},
			{"solo", false}, {"effects", Json::array()}});
	}
	return {{"groups", groups}, {"snapshots", Json::array()}, {"rate", 48000}, {"buffer", 512}, {"voices", 128}, {"virtualVoices", 512},
		{"doppler", 1.f}, {"speedOfSound", 343.f}, {"crossfade", 2.f}, {"muteOnFocusLoss", false}, {"channels", 2}};
}

Json Audio::Source()
{
	return {{"instanceId", LS_UUID::Generate()}, {"shape", "AudioSource"}, {"enabled", true}, {"clip", ""}, {"output", "SFX"},
		{"playOnAwake", false}, {"loop", false}, {"mute", false}, {"volume", 1.f}, {"pitch", 1.f}, {"priority", 128}, {"pan", 0.f},
		{"spatialBlend", 0.f}, {"doppler", 1.f}, {"spread", 0.f}, {"minDistance", 1.f}, {"maxDistance", 100.f}, {"rolloff", "Logarithmic"},
		{"timeMode", "Default"}, {"curve", {{0.f, 1.f}, {1.f, 0.f}}}, {"innerAngle", 360.f}, {"outerAngle", 360.f}, {"outerGain", 0.f},
		{"effects", Json::array()}, {"events", Json::object()}};
}

Json Audio::Player()
{
	return {{"clip", ""}, {"playlist", ""}, {"playOnAwake", true}, {"persistent", true}, {"loop", true}, {"fade", -1.f}, {"volume", 1.f},
		{"events", Json::object()}};
}

Json Audio::ClipSettings()
{
	return {{"load", "Automatic"}, {"mono", false}, {"loopStart", 0.0}, {"loopEnd", 0.0}};
}

Json Audio::Playlist()
{
	return {{"tracks", Json::array()}, {"repeat", "Playlist"}, {"shuffle", false}};
}

Json Audio::Effect(const std::string& kind)
{
	return {{"type", kind}, {"bypass", false}, {"mix", 1.f}, {"frequency", 1000.f}, {"delay", .25f}, {"feedback", .4f}, {"drive", 2.f},
		{"threshold", .5f}, {"ratio", 4.f}};
}

bool Audio::IsAudio(int type)
{
	return type == AUDIO_SOURCE || type == AUDIO_LISTENER || type == MUSIC_PLAYER;
}

std::string Audio::File(const Resource& resource)
{
	return resource.GetAssetsFile().empty() ? resource.GetProjectFile() : resource.GetAssetsFile();
}

namespace
{
	void ValidateFields(const Json& values, const Json& defaults)
	{
		if (!values.is_object())
			throw std::runtime_error("Expected audio properties");
		for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : values.items())
		{
			const std::string& key = keyEntry.key();
			const nlohmann::ordered_json& value = keyEntry.value();
			if (!defaults.contains(key))
				throw std::runtime_error("Unknown audio property " + key);
			const nlohmann::ordered_json& expected = defaults.at(key);
			if (expected.is_number() && value.is_number() && std::isfinite(value.get<float>()))
				continue;
			if (expected.type() != value.type() || expected.is_number())
				throw std::runtime_error("Invalid audio property " + key);
		}
	}

	void ValidateEffects(const Json& stack)
	{
		static const std::set<std::string> names = {"Low Pass", "High Pass", "Echo", "Reverb", "Distortion", "Compressor"};
		static const nlohmann::ordered_json defaults = Audio::Effect("");
		if (!stack.is_array() || stack.size() > 32)
			throw std::runtime_error("Invalid effect stack");
		for (const nlohmann::ordered_json& effect : stack)
		{
			ValidateFields(effect, defaults);
			if (!names.contains(effect.value("type", "")))
				throw std::runtime_error("Unknown audio effect");
		}
	}

	void ValidateStrip(const Json& group)
	{
		if (!group.at("mute").is_boolean() || !group.at("solo").is_boolean() || !std::isfinite(group.at("volume").get<float>()))
			throw std::runtime_error("Invalid mixer strip");
		ValidateEffects(group.at("effects"));
	}
}

void Audio::Patch(Json& settings, const Json& patch)
{
	ValidateFields(patch, settings);
	if (patch.contains("instanceId") || patch.contains("shape"))
		throw std::runtime_error("Cannot change audio entry identity");
	nlohmann::ordered_json next = settings;
	next.update(patch);
	if (next.contains("effects"))
		ValidateEffects(next.at("effects"));
	if (next.contains("events"))
	{
		for (const NlohmannUtilities::Item<nlohmann::ordered_json>& eventEntry : next.at("events").items())
		{
			const std::string& event = eventEntry.key();
			nlohmann::ordered_json& binding = eventEntry.value();
			if (!binding.is_object() || !binding.at("method").is_string() || !binding.at("target").is_string())
				throw std::runtime_error("Invalid audio event " + event);
		}
	}
	if (next.contains("curve"))
	{
		const nlohmann::ordered_json& points = next.at("curve");
		if (points.size() < 2)
			throw std::runtime_error("Use at least two attenuation points");
		float previous = -1;
		for (const nlohmann::ordered_json& point : points)
		{
			if (!point.is_array() || point.size() != 2 || !point.at(0).is_number() || !point.at(1).is_number() || point.at(0) < 0 ||
				point.at(0) > 1 || point.at(1) < 0 || point.at(1) > 1 || point.at(0).get<float>() <= previous)
				throw std::runtime_error("Expected ordered attenuation points in [0,1]");
			previous = point.at(0);
		}
		std::string mode = next.value("timeMode", "");
		if (mode != "Default" && mode != "Game" && mode != "World" && mode != "PauseOnly")
			throw std::runtime_error("Unknown audio time mode");
		std::string rolloff = next.value("rolloff", "");
		if (rolloff != "Linear" && rolloff != "Logarithmic" && rolloff != "Custom")
			throw std::runtime_error("Unknown audio rolloff");
	}
	if (next.contains("playlist") && !next.value("clip", "").empty() && !next.value("playlist", "").empty())
		throw std::runtime_error("Choose a clip or a playlist");
	settings = std::move(next);
}

void Audio::ValidateMixer(const Json& mixer)
{
	static const nlohmann::ordered_json defaults = DefaultMixer();
	ValidateFields(mixer, defaults);
	if (mixer.value("channels", 2) != 2)
		throw std::runtime_error("Use stereo output");
	std::map<std::string, std::string> parents;
	std::set<std::string> names;
	const nlohmann::ordered_json& groups = mixer.at("groups");
	if (!groups.is_array() || groups.size() > 128)
		throw std::runtime_error("Invalid mixer groups");
	for (const nlohmann::ordered_json& group : groups)
	{
		const std::string id = group.at("id").get<std::string>();
		const std::string name = group.at("name").get<std::string>();
		if (id.empty() || name.empty() || !names.insert(name).second || !parents.emplace(id, group.at("parent").get<std::string>()).second)
			throw std::runtime_error("Mixer groups need unique IDs and names");
		ValidateStrip(group);
	}
	std::set<std::string> snapshots;
	for (const nlohmann::ordered_json& snapshot : mixer.at("snapshots"))
	{
		std::string name = snapshot.at("name").get<std::string>();
		if (name.empty() || !snapshots.insert(name).second || !snapshot.at("groups").is_array())
			throw std::runtime_error("Invalid or duplicate snapshot");
		for (const nlohmann::ordered_json& group : snapshot.at("groups"))
		{
			if (!group.at("id").is_string())
				throw std::runtime_error("Invalid snapshot group");
			ValidateStrip(group);
		}
	}
	for (const char* id : {"Master", "Music", "SFX", "UI", "Ambience", "Voice"})
		if (!parents.contains(id))
			throw std::runtime_error("Missing built-in mixer group");
	if (!parents.at("Master").empty())
		throw std::runtime_error("Master must be the root");
	for (const std::pair<const std::string, std::string>& idEntry : parents)
	{
		const std::string& id = idEntry.first;
		int depth = 0;
		for (std::string current = id; current != "Master"; current = parents.at(current))
			if (++depth > 16 || !parents.contains(current))
				throw std::runtime_error("Invalid mixer routing or excessive nesting");
	}
}

void Audio::ValidatePlaylist(const Json& playlist)
{
	ValidateFields(playlist, Playlist());
	std::string mode = playlist.value("repeat", "Playlist");
	if (mode != "None" && mode != "Track" && mode != "Playlist")
		throw std::runtime_error("Invalid playlist repeat mode");
	if (!playlist.at("tracks").is_array())
		throw std::runtime_error("Playlist needs a tracks array");
	for (const nlohmann::ordered_json& track : playlist.at("tracks"))
	{
		if (track.value("clip", "").empty())
			throw std::runtime_error("Missing playlist track");
		ValidateFields(track, {{"clip", ""}, {"fade", -1.f}, {"volume", 1.f}});
	}
}

ResourceAudioPlaylist::ResourceAudioPlaylist(const std::string& id, const Json& data)
	: Resource(id, RESOURCE_TYPE::AUDIO_PLAYLIST), tracks(data)
{
}

ResourceAudioClip::ResourceAudioClip(const std::string& id) : Resource(id, RESOURCE_TYPE::AUDIO_CLIP), settings(Audio::ClipSettings())
{
}

nlohmann::JsonData ResourceAudioClip::SaveUnique(nlohmann::JsonData data)
{
	data.data["Audio"] = settings;
	return data;
}

void ResourceAudioClip::LoadUnique(nlohmann::JsonData data)
{
	if (data.data.contains("Audio"))
		settings.update(data.data.at("Audio"));
}

ComponentAudio::ComponentAudio(GameObject* node, CO_TYPE kind, const std::string& id) : Component(node, id)
{
	type = kind;
	if (type == AUDIO_SOURCE)
		settings = Json::array({Audio::Source()});
	else if (type == MUSIC_PLAYER)
		settings = Audio::Player();
	else
		settings = {{"overrideCamera", false}};
}

Json* ComponentAudio::Find(const std::string& instance)
{
	if (type != AUDIO_SOURCE)
		return &settings;
	for (nlohmann::ordered_json& entry : settings)
	{
		if (instance.empty() || entry.at("instanceId") == instance)
			return &entry;
	}
	return nullptr;
}

Json ComponentAudio::SaveUnique(nlohmann::JsonData data)
{
	data.data[type == AUDIO_SOURCE ? "Entries" : "Audio"] = settings;
	return data.data;
}

void ComponentAudio::LoadUnique(nlohmann::JsonData data)
{
	if (type == AUDIO_SOURCE)
	{
		settings.clear();
		for (const nlohmann::ordered_json& entry : data.data.at("Entries"))
		{
			nlohmann::ordered_json source = Audio::Source();
			source.update(entry);
			settings.push_back(std::move(source));
		}
	}
	else if (data.data.contains("Audio"))
		settings.update(data.data.at("Audio"));
}
