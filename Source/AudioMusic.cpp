#include "AudioSession.h"
#include "GameConfig.h"
#include "ModuleResources.h"
#include <algorithm>
#include <numeric>

using namespace Audio;

void Session::StopMusic(float fade)
{
	if (Audio::Voice* voice = Find("Music"))
	{
		if (fade <= 0 || voice->paused)
			EndVoice(*voice, false);
		else
		{
			Emit(*voice, "OnStop");
			voice->retiring = true;
			voice->fadeTime = fade;
		}
	}
	track = -1;
}

void Session::LoopMusic(Voice& voice, bool loop)
{
	voice.source["loop"] = loop;
	playlist["repeat"] = loop ? "Track" : "None";
}

void Session::PlayMusic(const Json& data, bool restart)
{
	std::string clip = data.value("clip", "");
	std::string list = data.value("playlist", "");
	Audio::Voice* current = Find("Music");
	bool same = list == music.value("playlist", "") && (!list.empty() || (current && clip == current->clip));
	if (current && !restart && same)
	{
		music = Player();
		music.update(data);
		current->source["events"] = music.at("events");
		current->owner = data.value("owner", "");
		current->source["volume"] = music.value("volume", 1.f) * playlist.at("tracks").at(order.at(track)).value("volume", 1.f);
		if (list.empty())
		{
			LoopMusic(*current, music.at("loop"));
		}
		return;
	}
	Json tracks = Playlist();
	if (!list.empty())
	{
		Resource* asset = ResourceProperties::Instance()->Find<Resource>(list.c_str());
		if (!asset || asset->GetType() != RESOURCE_TYPE::AUDIO_PLAYLIST)
			return;
		if (ResourceAudioPlaylist* simulation = dynamic_cast<ResourceAudioPlaylist*>(asset))
			tracks = simulation->tracks;
		else if (asset->GetAssetsFile().empty())
			tracks = Json::parse(GameFiles::Load(File(*asset)));
		else
			tracks = Json::parse(GameFiles::Read(std::filesystem::path(reinterpret_cast<const char8_t*>(File(*asset).c_str()))));
		ValidatePlaylist(tracks);
	}
	else
	{
		if (clip.empty() || !ResourceProperties::Instance()->Find<ResourceAudioClip>(clip.c_str()))
			return;
		tracks["tracks"].push_back({{"clip", clip}});
		tracks["repeat"] = data.value("loop", true) ? "Track" : "None";
	}
	if (tracks.at("tracks").empty())
		return;
	music = Player();
	music.update(data);
	playlist = std::move(tracks);
	order.resize(playlist.at("tracks").size());
	std::iota(order.begin(), order.end(), 0);
	if (playlist.value("shuffle", false))
		std::shuffle(order.begin(), order.end(), random);
	track = -1;
	Next(1, data.value("fade", -1.f), true);
}

void Session::Next(int step, float fade, bool manual)
{
	if (order.empty())
		return;
	int size = int(order.size());
	int next = track + step;
	std::string mode = playlist.value("repeat", "Playlist");
	if (!manual && mode == "Track")
		next = track;
	if (!manual && next >= size && mode == "None")
	{
		if (Find("Music"))
			return;
		if (music.value("playlist", "").empty())
		{
			track = -1;
			return;
		}
		Voice last;
		last.id = "Music";
		last.owner = music.value("owner", "");
		last.source = music;
		Emit(last, "OnPlaylistFinished");
		track = -1;
		return;
	}
	next = (next + size) % size;
	nlohmann::ordered_json& entry = playlist.at("tracks").at(order.at(next));
	if (fade < 0)
		fade = entry.value("fade", -1.f);
	if (fade < 0)
		fade = music.value("fade", -1.f);
	if (fade < 0)
		fade = mixer.value("crossfade", 2.f);
	bool switching = Find("Music") != nullptr;
	StopMusic(fade);
	track = next;
	Json source = Source();
	source["clip"] = entry.at("clip");
	source["volume"] = music.value("volume", 1.f) * entry.value("volume", 1.f);
	float upcoming = 0;
	if (mode == "Playlist" || (mode == "None" && next + 1 < size))
	{
		const nlohmann::ordered_json& following = playlist.at("tracks").at(order.at((next + 1) % size));
		upcoming = following.value("fade", -1.f);
		if (upcoming < 0)
			upcoming = music.value("fade", -1.f);
		if (upcoming < 0)
			upcoming = mixer.value("crossfade", 2.f);
	}
	source["fade"] = upcoming;
	source["loop"] = mode == "Track";
	source["events"] = music.at("events");
	source["output"] = "Music";
	if (Audio::Voice* voice = Play(source, music.value("owner", ""), false, true))
	{
		voice->fadeTime = fade;
		voice->fade = fade > 0 && (switching || music.value("fade", -1.f) > 0) ? 0.f : 1.f;
		Emit(*voice, "OnTrackChanged");
	}
}
