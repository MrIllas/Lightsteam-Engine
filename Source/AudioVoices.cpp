#include "AudioSession.h"
#include "ModuleResources.h"
#include "LSUUID.h"
#include <algorithm>
#include <cmath>

using namespace Audio;

namespace
{
	float Attenuation(const Json& source, float distance)
	{
		float minimum = std::max(.001f, source.value("minDistance", 1.f));
		float maximum = std::max(minimum + .001f, source.value("maxDistance", 100.f));
		if (distance <= minimum)
			return 1;
		if (distance >= maximum)
			return 0;
		float x = (distance - minimum) / (maximum - minimum);
		std::string rolloff = source.value("rolloff", "");
		if (rolloff == "Linear")
			return 1 - x;
		if (rolloff == "Custom")
		{
			float last = 0, gain = 1;
			for (const nlohmann::ordered_json& point : source.at("curve"))
			{
				float next = point.at(0), target = point.at(1);
				if (next > last && x <= next)
					return std::clamp(std::lerp(gain, target, (x - last) / (next - last)), 0.f, 1.f);
				last = next;
				gain = target;
			}
			return gain;
		}
		return (minimum / distance - minimum / maximum) / (1 - minimum / maximum);
	}

	float ConeGain(const Json& source, float cosine)
	{
		float inner = std::clamp(source.value("innerAngle", 360.f), 0.f, 360.f) * .5f;
		float outer = std::clamp(source.value("outerAngle", 360.f), 0.f, 360.f) * .5f;
		float angle = std::acos(std::clamp(cosine, -1.f, 1.f)) * RADTODEG;
		if (angle <= inner)
			return 1;
		float gain = std::clamp(source.value("outerGain", 0.f), 0.f, 1.f);
		if (angle >= outer)
			return gain;
		return std::lerp(1.f, gain, (angle - inner) / (outer - inner));
	}
}

Voice* Session::Find(const std::string& id)
{
	for (Audio::Voice& voice : voices)
		if (voice.id == id && !voice.shot && !voice.stopped && !voice.retiring)
			return &voice;
	return nullptr;
}

void Session::Emit(const Voice& voice, const char* event)
{
	if (preview || events.size() >= 2048)
		return;
	nlohmann::ordered_json bindings = voice.source.value("events", Json::object());
	events.push_back(
		{{"id", voice.id}, {"owner", voice.owner}, {"event", event}, {"clip", voice.clip}, {"binding", bindings.value(event, Json::object())}});
}

void Session::Recycle(Voice& voice)
{
	if (!voice.player)
		return;
	std::unique_ptr<Audio::Playback> item = std::move(voice.player);
	if (pool.size() >= size_t(std::clamp(mixer.value("voices", 128), 1, 1024)))
		return;
	// Detach from the live graph before reusing this stable allocation.
	std::destroy_at(item.get());
	std::construct_at(item.get());
	pool.push_back(std::move(item));
}

void Session::EndVoice(Voice& voice, bool finished)
{
	if (voice.stopped)
		return;
	if (!voice.retiring)
		Emit(voice, finished ? "OnFinished" : "OnStop");
	voice.stopped = true;
	Recycle(voice);
}

Voice* Session::Play(const Json& data, const std::string& owner, bool shot, bool isMusic, const ResourceAudioClip* audition)
{
	std::string clip = data.value("clip", "");
	const ResourceAudioClip* asset = audition ? audition : ResourceProperties::Instance()->Find<ResourceAudioClip>(clip.c_str());
	if (!asset)
		return nullptr;
	std::string key = data.value("instanceId", "");
	if (isMusic)
		key = "Music";
	if (!shot && !isMusic)
		if (Audio::Voice* existing = Find(key))
			EndVoice(*existing, false);

	Voice voice;
	voice.owner = owner;
	voice.id = key;
	voice.shot = shot;
	voice.music = isMusic;
	voice.source = data;
	voice.clip = clip;
	voice.file = File(*asset);
	voice.options = asset->settings;
	voice.duration = voice.options.value("seconds", 0.);
	std::string load = voice.options.value("load", "Automatic");
	double bytes = voice.duration * backend.rate * voice.options.value("channels", 2) * sizeof(float);
	voice.stream = load == "Streaming" || (load == "Automatic" && (isMusic || voice.duration > 10 || bytes > 4194304));
	if (shot)
		voice.source["loop"] = false;
	++counts[clip];
	if (!owner.empty())
		++ownerCounts[owner];
	voices.push_back(std::move(voice));
	Emit(voices.back(), "OnPlay");
	return &voices.back();
}

void Session::Retain(const Voice& voice)
{
	// Hold a reference to recent short clips so repeated one-shots share decoded data.
	constexpr uint64_t budget = 64 * 1024 * 1024;
	std::vector<Audio::Session::CachedClip>::iterator found = std::ranges::find(cache, voice.file, &CachedClip::file);
	if (found != cache.end())
	{
		std::rotate(found, found + 1, cache.end());
		return;
	}
	double estimated = voice.duration * backend.rate * std::max(1, voice.options.value("channels", 2)) * sizeof(float);
	if (voice.options.value("load", "") == "Compressed in Memory")
		estimated = voice.options.value("bytes", estimated);
	if (!(estimated >= 1 && estimated <= budget))
		return;
	uint64_t bytes = uint64_t(estimated);
	ma_resource_manager* manager = ma_engine_get_resource_manager(&backend.engine);
	while (!cache.empty() && (cachedBytes + bytes > budget || cache.size() >= 256))
	{
		ma_resource_manager_unregister_file(manager, cache.front().file.c_str());
		cachedBytes -= cache.front().bytes;
		cache.erase(cache.begin());
	}
	if (ma_resource_manager_register_file(manager, voice.file.c_str(), MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_ASYNC) == MA_SUCCESS)
	{
		cache.push_back({voice.file, bytes});
		cachedBytes += bytes;
	}
}

void Session::StartVoice(Voice& voice)
{
	std::unique_ptr<Playback> item;
	if (!pool.empty())
	{
		item = std::move(pool.back());
		pool.pop_back();
	}
	else
		item = std::make_unique<Playback>();
	if (!item->Open(backend.engine, voice.file, voice.options, voice.source.at("effects"), voice.stream, !offline, voice.cursor))
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot play audio clip %s", voice.file.c_str());
		EndVoice(voice, false);
		return;
	}
	item->rack.Connect(&buses.at(voice.group)->base);
	if (!voice.stream)
		Retain(voice);
	voice.player = std::move(item);
}

void Session::Spatialize(Voice& voice, float dt, float scale)
{
	const Json& data = voice.source;
	std::string output = data.value("output", "SFX");
	if (!buses.contains(output))
		output = "SFX";
	if (output != voice.group && voice.player)
		voice.player->rack.Connect(&buses.at(output)->base);
	voice.group = output;
	std::string mode = data.value("timeMode", "Default");
	if (mode == "Default")
	{
		mode = "World";
		if (output == "Music" || output == "UI")
			mode = "Game";
		if (output == "Voice")
			mode = "PauseOnly";
	}
	voice.pitch = std::clamp(data.value("pitch", 1.f), .01f, 4.f);
	if (mode == "World")
		voice.pitch *= scale;
	if (mode == "PauseOnly" && scale <= 0)
		voice.pitch = 0;
	if (voice.paused)
		voice.pitch = 0;
	voice.gain = data.value("mute", false) ? 0.f : std::clamp(data.value("volume", 1.f), 0.f, 4.f);
	voice.pan = data.value("pan", 0.f);
	float blend = std::clamp(data.value("spatialBlend", 0.f), 0.f, 1.f);
	if (blend > 0)
	{
		float3 delta = voice.pose.position - listener.position;
		float distance = delta.Length();
		float level = hasListener ? Attenuation(data, distance) : 0;
		if (hasListener && distance > .0001f)
		{
			float3 direction = delta / distance;
			level *= ConeGain(data, -direction.Dot(voice.pose.forward));
			voice.pan += direction.Dot(listener.right) * blend * (1 - data.value("spread", 0.f) / 360.f);
			if (voice.lastDistance >= 0 && dt > 0 && scale > 0)
			{
				float speed = std::max(1.f, mixer.value("speedOfSound", 343.f));
				float velocity = (distance - voice.lastDistance) / (dt * scale);
				float shift = velocity * data.value("doppler", 1.f) * mixer.value("doppler", 1.f) * blend;
				voice.pitch *= speed / std::clamp(speed + shift, .5f * speed, 2.f * speed);
			}
		}
		voice.lastDistance = distance;
		voice.gain *= std::lerp(1.f, level, blend);
	}
	voice.pan = std::clamp(voice.pan, -1.f, 1.f);
	if (voice.pitch > 0 && voice.fadeTime > 0)
	{
		float step = dt / voice.fadeTime;
		voice.fade = std::clamp(voice.fade + (voice.retiring ? -step : step), 0.f, 1.f);
	}
	voice.gain *= voice.fade;
	float priority = float(std::clamp(data.value("priority", 128), 0, 255));
	voice.score = (255 - priority) / 255.f + std::min(1.f, voice.gain);
	if (voice.music)
		voice.score += 6;
	if (output == "Voice" || output == "UI")
		voice.score += 3;
	if (voice.gain <= .00001f || voice.pitch <= 0)
		voice.score = -1;
}

void Session::UpdateVoices(float dt, float scale, bool tick)
{
	std::vector<Voice*> ranking;
	for (Audio::Voice& voice : voices)
	{
		if (voice.stopped)
			continue;
		Spatialize(voice, dt, scale);
		if (voice.retiring && voice.fade <= 0)
		{
			EndVoice(voice, false);
			continue;
		}
		ranking.push_back(&voice);
	}
	std::stable_sort(ranking.begin(), ranking.end(), [](Audio::Voice* a, Audio::Voice* b)
	{
		return a->score > b->score;
	});
	size_t limit = std::clamp(mixer.value("voices", 128), 1, 1024);
	size_t total = limit + std::clamp(mixer.value("virtualVoices", 512), 0, 8192);
	bool advance = false;
	float transitionSeconds = 0;
	for (size_t n = 0; n < ranking.size(); ++n)
	{
		Audio::Voice& voice = *ranking[n];
		if (n >= total)
		{
			EndVoice(voice, false);
			continue;
		}
		const nlohmann::ordered_json& data = voice.source;
		bool looping = data.value("loop", false);
		double previous = voice.cursor;
		bool finished = false, looped = false;
		// A paused single-step advances the timeline even if an asynchronous decoder is still loading.
		if (tick || n >= limit || voice.score < 0 || voice.file.empty())
		{
			if (voice.player)
			{
				float cursor = 0;
				if (ma_sound_get_cursor_in_seconds(&voice.player->sound, &cursor) == MA_SUCCESS)
					voice.cursor = cursor;
				Recycle(voice);
			}
			voice.cursor += dt * voice.pitch;
			double end = looping ? voice.options.value("loopEnd", 0.) : 0;
			double start = voice.options.value("loopStart", 0.);
			if (end <= 0)
				end = voice.duration;
			if (start < 0 || start >= end || (voice.duration > 0 && end > voice.duration))
			{
				start = 0;
				end = voice.duration;
			}
			if (end > 0 && voice.cursor >= end)
			{
				if (!looping)
					finished = true;
				else
				{
					voice.cursor = start + std::fmod(voice.cursor - start, end - start);
					looped = true;
				}
			}
		}
		else
		{
			if (voice.player && !voice.player->rack.Update(data.at("effects"), backend.rate))
				Recycle(voice);
			if (!voice.player)
				StartVoice(voice);
			if (!voice.player)
				continue;
			Audio::Playback& player = *voice.player;
			ma_sound* sound = &player.sound;
			player.rack.gain = voice.gain;
			player.rack.pan = voice.pan;
			ma_sound_set_looping(sound, looping);
			ma_sound_set_pitch(sound, voice.pitch);
			if (sound->pResourceManagerDataSource)
			{
				ma_result result = ma_resource_manager_data_source_result(sound->pResourceManagerDataSource);
				if (result != MA_SUCCESS && result != MA_BUSY)
				{
					LOG(LOG_TYPE::ATTENTION, "Cannot decode %s (%s)", voice.file.c_str(), ma_result_description(result));
					EndVoice(voice, false);
					continue;
				}
			}
			finished = ma_sound_at_end(sound) && !looping;
			if (!finished && !ma_sound_is_playing(sound))
				ma_sound_start(sound);
			float cursor = 0;
			if (ma_sound_get_cursor_in_seconds(sound, &cursor) == MA_SUCCESS)
			{
				voice.cursor = cursor;
				looped = looping && previous > voice.cursor + .001;
			}
			if (voice.duration <= 0)
			{
				float length = 0;
				if (ma_sound_get_length_in_seconds(sound, &length) == MA_SUCCESS)
					voice.duration = length;
			}
		}
		if (looped)
			Emit(voice, "OnLoop");
		if (voice.music && !voice.retiring && !looping && !voice.paused)
		{
			float fade = voice.source.value("fade", 0.f);
			double remaining = voice.duration - voice.cursor;
			if (finished || (voice.duration > 0 && fade > 0 && remaining <= std::min<double>(fade, voice.duration * .5)))
			{
				advance = true;
				transitionSeconds = finished ? 0.f : std::max(0.f, float(remaining));
			}
		}
		if (finished)
			EndVoice(voice, true);
	}
	std::erase_if(voices, [](const Voice& v)
	{
		return v.stopped;
	});
	if (advance)
		Next(1, transitionSeconds, false);
}
