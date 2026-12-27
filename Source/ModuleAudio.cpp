#include "ModuleAudio.h"
#include "AudioSession.h"
#include "Application.h"
#include "ModuleScene.h"
#include "ModuleCamera3D.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "PlayerAPI.h"
#include "GameTime.h"
#include <SDL3/SDL.h>
#include <unordered_map>
#include <algorithm>

using namespace Audio;

namespace
{
	Pose GetPose(GameObject* node)
	{
		auto* transform = node->GetComponent<ComponentTransform>(TRANSFORM);
		if (!transform) return {};
		auto rotation = transform->GetWorldRotation();
		return {transform->GetWorldMatrix().Transposed().TranslatePart(), rotation.Transform(float3(0, 0, 1)),
			rotation.Transform(float3(1, 0, 0))};
	}
}

Session::~Session()
{
	backend.Disconnect();
	for (const auto& clip : cache)
		ma_resource_manager_unregister_file(ma_engine_get_resource_manager(&backend.engine), clip.file.c_str());
}

void Session::Scan(GameObject* root, bool useEditor)
{
	std::set<std::string> current;
	std::unordered_multimap<std::string, size_t> attached;
	for (size_t i = 0; i < voices.size(); ++i)
	{
		const auto& voice = voices[i];
		if (!voice.stopped && !voice.music && !voice.owner.empty()) attached.emplace(voice.id, i);
	}
	auto cameras = CameraProperties::Instance();
	auto main = cameras->Main();
	if (!main)
	{
		for (auto* camera : cameras->gameCameras)
		{
			if (camera->Eligible() && camera->camera.options.mode == CameraOptions::Mode::Always)
			{
				main = camera;
				break;
			}
		}
	}
	GameObject* chosen = nullptr;
	int best = 0, competitors = 0;
	auto visit = [&](auto& self, GameObject* node) -> void
	{
		if (!node || !node->active) return;
		auto* ear = node->GetComponent<ComponentAudio>(AUDIO_LISTENER);
		if (ear && ear->active)
		{
			int weight = 0;
			if (ear->settings.value("overrideCamera", false)) weight = 3;
			else if (!node->GetComponent(CAMERA)) weight = 2;
			else if (main && main->owner == node) weight = 1;
			if (weight > best)
			{
				chosen = node;
				best = weight;
				competitors = 1;
			}
			else if (weight == best && weight > 0) ++competitors;
		}
		auto* sources = node->GetComponent<ComponentAudio>(AUDIO_SOURCE);
		if (sources && sources->active)
		{
			auto pose = GetPose(node);
			for (auto& entry : sources->settings)
			{
				if (!entry.value("enabled", true)) continue;
				std::string id = entry.at("instanceId");
				if (!active.contains(id) && entry.value("playOnAwake", false) && !Find(id))
				{
					if (Play(entry, node->uuid)) attached.emplace(id, voices.size() - 1);
				}
				current.insert(id);
				auto [first, end] = attached.equal_range(id);
				for (auto it = first; it != end; ++it)
				{
					auto& voice = voices.at(it->second);
					voice.pose = pose;
					if (!voice.shot && voice.clip != entry.value("clip", "")) EndVoice(voice, false);
					else if (!voice.shot && voice.source != entry) voice.source = entry;
				}
			}
		}
		auto* player = node->GetComponent<ComponentAudio>(MUSIC_PLAYER);
		if (player && player->active)
		{
			current.insert(player->uuid);
			if (!active.contains(player->uuid) && player->settings.value("playOnAwake", true))
			{
				auto config = player->settings;
				config["owner"] = node->uuid;
				config["token"] = player->uuid;
				try
				{
					PlayMusic(config, false);
				}
				catch (const std::exception& e)
				{
					LOG(LOG_TYPE::ATTENTION, "Cannot start music on %s (%s)", node->name.c_str(), e.what());
				}
			}
			else if (music.value("token", "") == player->uuid && track >= 0)
			{
				if (auto* voice = Find("Music"))
				{
					float volume = player->settings.value("volume", 1.f);
					if (volume != music.value("volume", 1.f))
					{
						music["volume"] = volume;
						voice->source["volume"] = volume * playlist.at("tracks").at(order.at(track)).value("volume", 1.f);
					}
					music["persistent"] = player->settings.at("persistent");
					if (music.value("playlist", "").empty()) voice->source["loop"] = player->settings.at("loop");
				}
			}
		}
		for (auto* child : node->children) self(self, child);
	};
	visit(visit, root);
	active.swap(current);
	for (auto& voice : voices)
	{
		if (!voice.music && !voice.owner.empty() && !active.contains(voice.id)) EndVoice(voice, false);
	}
	if (!music.value("persistent", true) && music.contains("token") && !active.contains(music.at("token").get<std::string>()))
		StopMusic(mixer.value("crossfade", 2.f));
	if (competitors > 1 && !warnListeners)
	{
		LOG(LOG_TYPE::ATTENTION, "Multiple AudioListeners have equal priority. Using %s.", chosen->name.c_str());
	}
	warnListeners = competitors > 1;
	if (!chosen && main && !main->owner->GetComponent(AUDIO_LISTENER)) chosen = main->owner;
	hasListener = chosen != nullptr || useEditor;
	if (useEditor)
	{
		auto& view = cameras->editorCamera;
		listener = {view.frustum.pos, view.frustum.front, view.frustum.WorldRight()};
	}
	else if (chosen) listener = GetPose(chosen);
}

ModuleAudio::ModuleAudio(Application* application) : Module(application, true)
{
	name = "Audio";
}

ModuleAudio::~ModuleAudio() = default;

void ModuleAudio::Begin(const GameConfig& game, bool silent)
{
	Stop();
	auto next = std::make_unique<Session>();
	next->gameId = game.gameId;
	next->offline = silent;
	auto config = DefaultMixer();
	if (game.audio.is_object()) config.update(game.audio);
	ValidateMixer(config);
	if (!next->backend.Open(config, app && app->game))
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot initialize miniaudio");
		return;
	}
	next->Configure(config);
	next->Mix(0);
	session = std::move(next);
}

void ModuleAudio::Preview(const GameConfig& game, bool scene)
{
	if (!GameTime::IsStopped()) return;
	Begin(game);
	if (!session) return;
	scenePreview = scene;
	preview = true;
	session->preview = true;
}

void ModuleAudio::Audition(const ResourceAudioClip& clip, float volume, bool loop, float time)
{
	if (!GameTime::IsStopped()) return;
	Preview(PlayerAPI::GetSettings(), false);
	if (!session) return;
	auto data = Source();
	data["clip"] = clip.GetUUID();
	data["loop"] = loop;
	data["volume"] = volume;
	data["output"] = "Music";
	if (auto* voice = session->Play(data, "", false, true, &clip))
		voice->cursor = time >= voice->duration ? 0 : time;
}

void ModuleAudio::Leave()
{
	if (!session) return;
	for (auto& v : session->voices)
	{
		if (!v.music) session->EndVoice(v, false);
		else
		{
			v.source["events"] = Json::object();
			v.owner.clear();
		}
	}
	session->music.erase("owner");
	session->music.erase("token");
	session->music["events"] = Json::object();
	if (!session->music.value("persistent", true)) session->StopMusic(session->mixer.value("crossfade", 2.f));
	session->active.clear();
	session->events.clear();
}

void ModuleAudio::Stop()
{
	session.reset();
	preview = scenePreview = false;
}

bool ModuleAudio::CleanUp()
{
	Stop();
	return true;
}

void ModuleAudio::Pause(bool value)
{
	if (!session) return;
	auto& backend = session->backend;
	backend.paused.store(value);
	if (value && backend.connected) backend.Disconnect();
}

UpdateStatus ModuleAudio::Update()
{
	if (preview && !GameTime::IsStopped()) Stop();
	return UPDATE_CONTINUE;
}

void ModuleAudio::Frame(float dt, bool tick)
{
	if (!session || (!tick && !preview && GameTime::IsPaused())) return;
	auto& s = *session;
	float scale = tick || preview ? 1.f : WorldTime::Get().scale;
	if (!tick && !preview && dt > 0) scale = float(WorldTime::Get().delta / dt);
	if (!preview || scenePreview) s.Scan(SceneProperties::Instance()->root, scenePreview);
	s.Mix(dt);
	s.UpdateVoices(dt, scale, tick);
	auto& backend = s.backend;
	if (backend.connected && backend.lost.load()) backend.Disconnect();
	if (tick && backend.connected) backend.Disconnect();
	backend.silent = s.mixer.value("muteOnFocusLoss", false) && !SDL_GetKeyboardFocus();
	s.retry -= dt;
	if (!s.offline && !tick && !backend.connected && s.retry <= 0 && !s.voices.empty())
	{
		if (!backend.Connect())
		{
			if (!s.warnedDevice) LOG(LOG_TYPE::ATTENTION, "Audio output unavailable. Continuing silently.");
			s.warnedDevice = true;
			s.retry = 3;
		}
	}
	if (backend.connected) s.warnedDevice = false;
	else if (!s.offline || !s.voices.empty()) backend.Advance(dt);
}

Json ModuleAudio::Command(GameObject* owner, const std::string& action, const Json& args)
{
	if (!session)
	{
		if (action == "events") return Json::array();
		throw std::runtime_error("Audio session is not running");
	}
	return session->Process(owner, action, args);
}

void ModuleAudio::Cue(const std::string& clip, const std::string& group)
{
	if (!session || clip.empty()) return;
	auto data = Source();
	data["clip"] = clip;
	data["output"] = group;
	session->Play(data, "", true);
}

Json ModuleAudio::Mixer() const
{
	return session ? session->mixer : DefaultMixer();
}

void ModuleAudio::SetMixer(const Json& settings)
{
	if (session) session->Configure(settings);
}

void ModuleAudio::Render(float* samples, unsigned frames)
{
	if (session && !session->backend.connected) session->backend.Render(samples, frames);
}

Json ModuleAudio::Stats() const
{
	Json result = {{"active", 0}, {"virtual", 0}, {"streams", 0}, {"clips", 0}, {"memory", 0},
		{"ms", 0.f}, {"cpu", 0.f}, {"overruns", 0}, {"device", "Silent"}, {"music", ""},
		{"counts", Json::object()}, {"meters", Json::object()}, {"playing", Json::array()}};
	if (!session) return result;
	auto& b = session->backend;
	if (b.connected) result["device"] = std::string(b.device.playback.name);
	result["ms"] = b.milliseconds.load();
	result["cpu"] = b.milliseconds.load() * b.rate / (10.f * b.buffer);
	result["overruns"] = b.overruns.load();
	result["rate"] = b.rate;
	result["buffer"] = b.buffer;
	result["counts"] = session->counts;
	result["ownerCounts"] = session->ownerCounts;
	std::set<std::string> cached;
	unsigned real = 0, virtualCount = 0, streams = 0;
	uint64_t bytes = session->cachedBytes;
	for (const auto& item : session->cache) cached.insert(item.file);
	for (auto& v : session->voices)
	{
		if (v.stopped) continue;
		if (v.player)
		{
			++real;
			if (v.stream) ++streams;
			else if (cached.insert(v.file).second)
				bytes += uint64_t(v.duration * b.rate * v.options.value("channels", 2) * sizeof(float));
		}
		else ++virtualCount;
		if (v.music && !v.retiring) result["music"] = v.clip;
		result["playing"].push_back({{"clip", v.clip}, {"volume", v.gain}, {"time", v.cursor},
			{"owner", v.owner}, {"paused", v.paused || v.pitch <= 0}, {"group", v.group}, {"id", v.id}});
	}
	result["memory"] = bytes;
	result["clips"] = cached.size();
	result["active"] = real;
	result["virtual"] = virtualCount;
	result["streams"] = streams;
	for (auto& [id, rack] : session->buses)
		result["meters"][id] = {rack->left.load(), rack->right.load()};
	return result;
}
