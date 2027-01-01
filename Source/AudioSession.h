#pragma once
#include "Tools/MiniaudioUtilities.h"
#include "MathGeoLib/include/Math/float3.h"
#include <map>
#include <set>
#include <random>
#include <unordered_map>

namespace Audio
{
	struct Pose
	{
		float3 position = {0, 0, 0}, forward = {0, 0, 1}, right = {-1, 0, 0};
	};

	struct Voice
	{
		std::string id, owner, clip, file, group;
		Json source, options;
		Pose pose;
		bool music = false, shot = false, paused = false, stopped = false, stream = false, retiring = false;
		float gain = 1, pan = 0, pitch = 1, lastDistance = -1;
		float fade = 1, fadeTime = 0, score = 0;
		double cursor = 0, duration = 0;
		std::unique_ptr<Playback> player;
	};

	struct Session
	{
		Backend backend;
		Json mixer, events = Json::array(), from, target;
		std::map<std::string, std::unique_ptr<Rack>> buses;
		std::map<std::string, float> preferences;
		std::map<std::string, int> counts, ownerCounts;
		std::set<std::string> active;
		std::vector<Voice> voices;
		std::vector<std::unique_ptr<Playback>> pool;
		struct CachedClip
		{
			std::string file;
			uint64_t bytes;
		};
		std::vector<CachedClip> cache;
		uint64_t cachedBytes = 0;
		void Retain(const Voice& voice);
		std::string gameId;
		bool offline = false, warnedDevice = false, preview = false, hasListener = false, warnListeners = false;
		float retry = 0, transition = 0, elapsed = 0;
		std::string easing;
		Pose listener;
		Json music = Player(), playlist = Playlist();
		std::vector<int> order;
		int track = -1;
		std::mt19937 random{std::random_device{}()};

		~Session();
		void Configure(const Json& config);
		void Mix(float dt);
		void Snapshot(const std::string& name, float seconds, const std::string& curve);
		Json& Group(const std::string& id);
		void Preference(const std::string& action);
		// Voices playing each AudioSource entry, as positions in the voice list.
		using VoiceIndices = std::unordered_multimap<std::string, size_t>;
		void Scan(GameObject* root, bool useEditor);
		void ScanSources(GameObject* node, const ComponentAudio& sources, VoiceIndices& attached, std::set<std::string>& current);
		void ScanPlayer(GameObject* node, const ComponentAudio& player);
		void UpdateVoices(float dt, float scale, bool tick);
		void Spatialize(Voice& voice, float dt, float scale);
		void StartVoice(Voice& voice);
		void Recycle(Voice& voice);
		void EndVoice(Voice& voice, bool finished);
		void Emit(const Voice& voice, const char* event);
		Voice* Find(const std::string& id);
		Voice* Play(
			const Json& data, const std::string& owner, bool shot = false, bool isMusic = false, const ResourceAudioClip* audition = nullptr);
		void LoopMusic(Voice& voice, bool loop);
		void PlayMusic(const Json& data, bool restart);
		void Next(int step, float fade, bool manual);
		void StopMusic(float fade);
		Json Process(GameObject* node, const std::string& action, const Json& args);
	};
}
