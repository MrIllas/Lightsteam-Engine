#include "AudioSession.h"
#include "Tools/NlohmannUtilities.h"
#include "ModuleScene.h"
#include "GameObject.h"
#include "LSUUID.h"

using namespace Audio;

namespace
{
	Json Entry(GameObject* node, const Json& source)
	{
		return {{"owner", node->uuid}, {"shape", "AudioSource"}, {"instanceId", source.at("instanceId")}};
	}

	Json FindEntry(GameObject* node, const std::string& id)
	{
		ComponentAudio* group = node->GetComponent<ComponentAudio>(AUDIO_SOURCE);
		if (group)
			if (nlohmann::ordered_json* entry = group->Find(id))
				return Entry(node, *entry);
		for (GameObject* child : node->children)
		{
			nlohmann::ordered_json found = FindEntry(child, id);
			if (!found.is_null())
				return found;
		}
		return nullptr;
	}

	Json SourceEntries(GameObject* node, const Json& args, const std::string& action)
	{
		ComponentAudio* group = node->GetComponent<ComponentAudio>(AUDIO_SOURCE);
		const nlohmann::ordered_json& value = args.at("value");
		if (action == "audioSources")
		{
			if (!value.is_null())
			{
				if (!node->GetComponent(TRANSFORM))
					node->CreateComponent(TRANSFORM);
				if (!group)
					group = static_cast<ComponentAudio*>(node->CreateComponent(AUDIO_SOURCE));
				else
					group->settings.push_back(Source());
				return Entry(node, group->settings.back());
			}
			nlohmann::ordered_json list = Json::array();
			if (group)
				for (nlohmann::ordered_json& item : group->settings)
					list.push_back(Entry(node, item));
			return list;
		}
		std::string id = args.value("id", "");
		nlohmann::ordered_json* entry = group ? group->Find(id) : nullptr;
		if (!entry)
		{
			if (value.is_null())
				return nullptr;
			throw std::runtime_error("Missing AudioSource");
		}
		if (action == "audioSourceEnabled")
			return entry->at("enabled");
		if (value == "remove")
		{
			std::vector<nlohmann::ordered_json>& rows = group->settings.get_ref<Json::array_t&>();
			std::erase_if(rows, [&](nlohmann::ordered_json& item)
			{
				return item.at("instanceId") == id;
			});
			if (rows.empty())
				node->DeleteComponent(AUDIO_SOURCE);
			return true;
		}
		if (value.is_object())
			Patch(*entry, value);
		return *entry;
	}
}

Json Session::Process(GameObject* node, const std::string& action, const Json& args)
{
	if (action == "events")
		return std::exchange(events, Json::array());
	if (action == "findAudioSource")
		return FindEntry(SceneProperties::Instance()->root, args.at("id"));
	if (node && action.starts_with("audioSource"))
		return SourceEntries(node, args, action);
	if (action == "preview" && preview)
	{
		if (Audio::Voice* v = Find("Music"))
		{
			v->source["volume"] = args.at("volume");
			LoopMusic(*v, args.at("loop"));
		}
		return true;
	}
	if (action == "snapshot")
	{
		Snapshot(args.at("name"), args.value("seconds", 0.f), args.value("curve", "Smooth"));
		return true;
	}
	if (action == "preference")
	{
		Preference(args.at("action"));
		return true;
	}
	if (action == "mixer")
		return mixer;
	if (action == "group")
	{
		nlohmann::ordered_json& group = Group(args.at("name"));
		std::string id = group.at("id").get<std::string>();
		if (args.contains("level"))
			preferences[id] = std::clamp(args.at("level").get<float>(), 0.f, 1.f);
		if (args.contains("patch"))
		{
			nlohmann::ordered_json updated = mixer;
			for (nlohmann::ordered_json& g : updated.at("groups"))
				if (g.at("id") == id)
					for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : args.at("patch").items())
					{
						const std::string& key = keyEntry.key();
						const nlohmann::ordered_json& value = keyEntry.value();
						if (key == "volume" || key == "mute" || key == "solo" || key == "effects")
							g[key] = value;
					}
			Configure(updated);
		}
		nlohmann::ordered_json result = Group(id);
		result["level"] = preferences.contains(id) ? preferences.at(id) : 1.f;
		return result;
	}
	if (action == "point")
	{
		nlohmann::ordered_json data = Source();
		data.update(args);
		Audio::Voice* voice = Play(data, "", true);
		if (!voice)
			return false;
		if (args.contains("position"))
		{
			const nlohmann::ordered_json& pos = args.at("position");
			voice->pose.position = {pos.at("X"), pos.at("Y"), pos.at("Z")};
		}
		return true;
	}
	if (action == "next" || action == "previous")
	{
		Next(action == "next" ? 1 : -1, args.value("fade", -1.f), true);
		return true;
	}
	if (action == "playMusic")
	{
		PlayMusic(args, args.value("restart", false));
		return true;
	}
	if (action == "settings" && node)
	{
		ComponentAudio* part = node->GetComponent<ComponentAudio>(args.value("listener", false) ? AUDIO_LISTENER : MUSIC_PLAYER);
		if (!part || part->uuid != args.value("token", ""))
			throw std::runtime_error("Missing audio component");
		if (args.contains("patch"))
			Patch(part->settings, args.at("patch"));
		return part->settings;
	}
	if (action == "playPlayer" && node)
	{
		ComponentAudio* part = node->GetComponent<ComponentAudio>(MUSIC_PLAYER);
		if (!part || !part->active)
			return false;
		nlohmann::ordered_json data = part->settings;
		data["owner"] = node->uuid;
		data["token"] = part->uuid;
		PlayMusic(data, args.value("restart", false));
		return true;
	}
	std::string id = args.value("id", "Music");
	if (action == "play" || action == "shot")
	{
		ComponentAudio* sources = node ? node->GetComponent<ComponentAudio>(AUDIO_SOURCE) : nullptr;
		nlohmann::ordered_json* entry = sources ? sources->Find(id) : nullptr;
		if (!entry || !sources->active || !entry->value("enabled", true))
			return false;
		Json data = *entry;
		if (action == "shot")
		{
			data["clip"] = args.at("clip");
			data["volume"] = data.value("volume", 1.f) * args.value("volume", 1.f);
		}
		return Play(data, node->uuid, action == "shot") != nullptr;
	}
	Audio::Voice* voice = Find(id);
	if (action == "state")
	{
		return Json{{"playing", voice && !voice->paused}, {"paused", voice && voice->paused}, {"time", voice ? voice->cursor : 0.},
			{"length", voice ? voice->duration : 0.}, {"clip", voice ? voice->clip : ""}, {"track", track >= 0 ? order.at(track) : -1}};
	}
	if (action == "stop" && id == "Music")
	{
		float fade = args.value("fade", 0.f);
		for (Audio::Voice& v : voices)
			if (v.music && v.retiring && (fade <= 0 || v.paused))
				EndVoice(v, false);
		StopMusic(fade);
		return true;
	}
	bool reported = false;
	for (Audio::Voice& v : voices)
	{
		if (v.id != id || v.stopped)
			continue;
		if (action == "stop")
			EndVoice(v, false);
		else if (action == "pause" || action == "resume")
		{
			bool paused = action == "pause";
			// One-shots and a fading track share the ID. Report the change once.
			if (v.paused != paused && !v.retiring && !reported)
			{
				Emit(v, paused ? "OnPause" : "OnResume");
				reported = true;
			}
			v.paused = paused;
		}
		else if (action == "seek" && !v.shot && !v.retiring)
		{
			v.cursor = std::clamp(args.value("seconds", 0.), 0., v.duration > 0 ? v.duration : 864000.);
			if (v.player)
				ma_sound_seek_to_second(&v.player->sound, float(v.cursor));
		}
	}
	return true;
}
