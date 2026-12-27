#include <SDL3/SDL.h>
#include "AudioTest.h"
#include "AudioSession.h"
#include "GameArchive.h"
#include "GameConfig.h"
#include "ModuleResources.h"
#include "Camera.h"
#include "GameObject.h"
#include "PhysFS/include/physfs.h"
#include "LSUUID.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>

namespace
{
	using namespace Audio;
	namespace fs = std::filesystem;

	void Check(bool condition, const char* message)
	{
		if (!condition) throw std::runtime_error(message);
	}

	std::string Signal()
	{
		constexpr unsigned frames = 48000;
		std::string wav = "RIFF";
		auto put = [&](unsigned v, int bytes)
		{
			for (int i = 0; i < bytes; ++i) wav.push_back(char(v >> (8 * i)));
		};
		put(frames * 2 + 36, 4);
		wav += "WAVEfmt ";
		put(16, 4);
		put(1, 2);
		put(1, 2);
		put(frames, 4);
		put(frames * 2, 4);
		put(2, 2);
		put(16, 2);
		wav += "data";
		put(frames * 2, 4);
		for (unsigned i = 0; i < frames; ++i) put((i * 5333u) % 2048 - 1024, 2);
		return wav;
	}

	void Prepare(Session& session, bool archive)
	{
		session.offline = true;
		auto mixer = DefaultMixer();
		Check(session.backend.Open(mixer, archive), "No offline engine");
		session.Configure(mixer);
		session.Mix(0);
		session.hasListener = true;
	}

	float Render(Session& session, int n = 8)
	{
		float peak = 0;
		float samples[1024]{};
		for (int j = 0; j < n; ++j)
		{
			session.backend.Render(samples, 512);
			for (float sample : samples)
			{
				Check(std::isfinite(sample), "Invalid sample");
				peak = std::max(peak, std::abs(sample));
			}
		}
		return peak;
	}

	void Verify(ResourceAudioClip& asset, bool packed)
	{
		Session s;
		Prepare(s, packed);
		auto source = Source();
		source["clip"] = asset.GetUUID();
		source["loop"] = true;
		source["spatialBlend"] = 1;
		source["mono"] = true;
		for (auto kind : {"Low Pass", "High Pass", "Distortion", "Compressor", "Reverb", "Echo"})
		{
			auto effect = Effect(kind);
			effect["mix"] = .25;
			source["effects"].push_back(effect);
		}
		auto* voice = s.Play(source, "");
		Check(voice != nullptr, "Clip not found");
		voice->pose.position = {-2, 0, 0};
		s.UpdateVoices(.016f, 1, false);
		Check(voice->player && voice->pan > .99f && voice->gain < .6f, "Spatial sound");
		Check(Render(s) > .00001f, "Effects produced silence");
		s.UpdateVoices(.016f, 0, false);
		auto cursor = voice->cursor;
		Check(Render(s) == 0 && !voice->player, "Paused world is audible");
		Check(s.pool.size() == 1 && s.cache.size() == 1, "Reusable voice or cache missing");
		s.UpdateVoices(.016f, 0, false);
		Check(voice->cursor == cursor, "Paused voice has advanced");
		s.UpdateVoices(1.f / 60, 1, true);
		Check(std::abs(voice->cursor - cursor - 1. / 60) < .00001 && !voice->player, "Single step did not advance silently");
		voice->options["loopStart"] = .1;
		voice->options["loopEnd"] = .25;
		voice->cursor = .24;
		s.UpdateVoices(.03f, 1, true);
		Check(std::abs(voice->cursor - .12) < .00001 && s.events.back().at("event") == "OnLoop", "Intro loop region");
		s.UpdateVoices(.016f, .5f, false);
		Check(voice->pitch == .5f, "Slow motion rate");
		s.UpdateVoices(.016f, 3, false);
		Check(voice->pitch == 3, "Acceleration rate");
		auto target = s.mixer.at("groups");
		target[2]["volume"] = 0;
		s.mixer["snapshots"].push_back({{"name", "Mute"}, {"groups", target}});
		s.Snapshot("Mute", 1, "Linear");
		s.Mix(.5f);
		Check(s.Group("SFX").at("volume") == .5f, "Snapshot interpolation");
		s.Mix(.5f);
		Check(Render(s) < .00001f, "Muted group");
		s.voices.clear();
		s.PlayMusic({{"clip", asset.GetUUID()}, {"loop", true}}, false);
		s.UpdateVoices(.016f, 0, false);
		Check(s.Find("Music") && s.Find("Music")->stream && Render(s) > 0, "Streamed music during pause");
		s.Process(nullptr, "seek", {{"seconds", .4}});
		Render(s, 1);
		s.Process(nullptr, "stop", {{"fade", .25}});
		s.UpdateVoices(.3f, 1, false);
		Check(s.voices.empty(), "Fade failed to release stream");
		s.mixer["voices"] = 2;
		s.mixer["virtualVoices"] = 3;
		for (int n = 0; n < 8; ++n) s.Play(source, "", true);
		s.UpdateVoices(.016f, 1, false);
		Check(s.voices.size() == 5 && std::count_if(s.voices.begin(), s.voices.end(), [](auto& v) { return bool(v.player); }) == 2,
			"Voice caps");
	}

	void VerifyPlaylist()
	{
		auto& resources = ResourceProperties::Instance()->resources;
		auto* clip = new ResourceAudioClip("simulated");
		clip->settings["seconds"] = 1.;
		resources["simulated"] = clip;
		auto playlist = Playlist();
		playlist["repeat"] = "None";
		for (float fade : {0.f, .2f})
			playlist["tracks"].push_back({{"clip", "simulated"}, {"fade", fade}});
		resources["list"] = new ResourceAudioPlaylist("list", playlist);

		Session s;
		Prepare(s, false);
		s.PlayMusic({{"playlist", "list"}}, false);
		s.UpdateVoices(.7f, 0, false);
		Check(s.track == 0, "Early playlist advance");
		s.UpdateVoices(.12f, 0, false);
		Check(s.track == 1 && s.voices.size() == 2, "Playlist crossfade");
		s.UpdateVoices(.1f, 1, false);
		Check(s.voices[0].fade < .5f && s.voices[1].fade > .5f, "Overlapping fades");
		s.Process(nullptr, "pause", Json::object());
		auto position = s.Find("Music")->cursor;
		s.UpdateVoices(.5f, 1, false);
		Check(s.Find("Music")->cursor == position, "Paused playlist advanced");
		s.Process(nullptr, "resume", Json::object());
		s.UpdateVoices(.95f, 1, false);
		Check(!s.Find("Music") && s.events.back().at("event") == "OnPlaylistFinished", "Playlist did not finish");

		s.PlayMusic({{"playlist", "list"}}, false);
		s.Next(-1, .2f, true);
		Check(s.track == 1, "Previous track");
		s.Process(nullptr, "stop", Json::object());
		s.UpdateVoices(.01f, 1, false);
		Check(s.voices.empty(), "Stopped music left a fading track");
		auto source = Source();
		source["clip"] = "simulated";
		source["output"] = "Voice";
		s.Play(source, "");
		s.UpdateVoices(.1f, 0, false);
		Check(s.voices.front().cursor == 0, "Voice ignored world pause");
		s.UpdateVoices(.1f, 4, false);
		Check(std::abs(s.voices.front().cursor - .1) < .001, "Voice followed world acceleration");
		auto cycle = s.mixer;
		cycle["groups"][1]["parent"] = "UI";
		cycle["groups"][3]["parent"] = "Music";
		bool rejected = false;
		try
		{
			s.Configure(cycle);
		}
		catch (const std::exception&)
		{
			rejected = true;
		}
		Check(rejected && s.Group("Music").at("parent") == "Master", "Mixer accepted a cycle");
	}

	void VerifyScene()
	{
		GameObject root("Scene");
		auto* ear = new GameObject("Listener");
		root.AddChildren(ear);
		ear->CreateComponent(AUDIO_LISTENER);
		auto* player = new GameObject("Player");
		root.AddChildren(player);
		player->CreateComponent(MUSIC_PLAYER);
		auto& settings = player->GetComponent<ComponentAudio>(MUSIC_PLAYER)->settings;
		settings["clip"] = "simulated";
		settings["loop"] = true;

		Session s;
		Prepare(s, false);
		s.Scan(&root, false);
		Camera view;
		view.frustum.front = s.listener.forward;
		view.frustum.up = float3::unitY;
		Check(s.hasListener && s.listener.right.Equals(view.frustum.WorldRight()), "Listener and camera sides differ");

		s.UpdateVoices(1.2f, 1, false);
		Check(s.Find("Music") && s.Find("Music")->cursor < .5, "Looping music stopped");
		settings["loop"] = false;
		s.Scan(&root, false);
		s.UpdateVoices(.9f, 1, false);
		Check(!s.Find("Music"), "Music repeated after disabling Loop");
	}

	void VerifyEvents()
	{
		Session s;
		Prepare(s, false);
		auto source = Source();
		source["clip"] = "simulated";
		source["instanceId"] = "source";
		s.Play(source, "");
		s.Play(source, "", true);
		s.Play(source, "", true);
		s.events.clear();
		s.Process(nullptr, "pause", {{"id", "source"}});
		s.Process(nullptr, "resume", {{"id", "source"}});
		Check(s.events.size() == 2 && s.events[0].at("event") == "OnPause" && s.events[1].at("event") == "OnResume",
			"Repeated pause events");

		auto mixer = s.mixer;
		mixer["groups"][2]["volume"] = .5f;
		s.Configure(mixer);
		s.Mix(0);
		const auto id = mixer["groups"][2].at("id").get<std::string>();
		mixer["groups"][2]["effects"].push_back(Effect("Echo"));
		s.Configure(mixer);
		Check(s.buses.at(id)->gain == .5f, "Changing effects reset the group level");
	}

	void VerifyDevice(ResourceAudioClip& asset)
	{
		Session s;
		Prepare(s, false);
		s.offline = false;
		s.backend.silent = true;
		auto data = Source();
		data["clip"] = asset.GetUUID();
		data["loop"] = true;
		s.Play(data, "");
		s.PlayMusic({{"clip", asset.GetUUID()}}, false);
		s.UpdateVoices(.01f, 1, false);
		for (int pass = 0; pass < 2; ++pass)
		{
			Check(s.backend.Connect(), "No playback device");
			for (int frame = 0; frame < 35; ++frame)
			{
				SDL_Delay(10);
				s.UpdateVoices(.01f, 1, false);
			}
			Check(s.voices.size() == 2 && s.voices.front().cursor > 0 && s.Find("Music") && s.Find("Music")->cursor > 0,
				"Silent device test did not advance");
			Check(s.buses.at("Master")->left.load() > 0, "No signal reached device mixer");
			printf("PASS muted device callback %d, %.3f ms last mix, %u missed deadlines\n", pass, s.backend.milliseconds.load(),
				s.backend.overruns.load());
			s.backend.Disconnect();
		}
	}

	void VerifyCodecs(ResourceAudioClip& clip, const fs::path& directory)
	{
		for (auto extension : {".wav", ".ogg", ".mp3", ".flac"})
		{
			auto name = std::string("Audio/signal") + extension;
			auto bytes = GameFiles::Read(directory / ("signal" + std::string(extension)));
			GameFiles::Write(name, bytes);
			auto info = Audio::Inspect(name, 512);
			printf("%s %d channels, %d Hz, %.3f seconds\n", extension, info.channels, info.rate, info.seconds);
			Check(info.seconds > 0 && !info.peaks.empty(), "Codec waveform");
			clip.SetAssetsFile(name);
			clip.SetProjectFile(name);
			clip.settings["seconds"] = info.seconds;
			Verify(clip, false);
			GameArchive archive("Codecs", true);
			archive.Add(name, bytes);
			archive.Finish();
			Check(PHYSFS_mount("Codecs/Resources.pak", nullptr, 1) != 0, "Mount codec package");
			clip.SetAssetsFile("");
			Verify(clip, true);
			Check(PHYSFS_unmount("Codecs/Resources.pak") != 0, "Leaked codec stream");
		}
	}

	void Benchmark(ResourceAudioClip& clip)
	{
		puts("voices,mean_ms,median_ms,p99_ms,buffer_ms,missed");
		for (int count : {32, 64, 128, 256})
		{
			Session s;
			Prepare(s, false);
			s.mixer["voices"] = count;
			auto data = Source();
			data["clip"] = clip.GetUUID();
			data["loop"] = true;
			data["spatialBlend"] = 1.f;
			for (int i = 0; i < count; ++i)
			{
				data["instanceId"] = LS_UUID::Generate();
				auto* v = s.Play(data, "");
				v->pose.position = {float(i % 13 - 6), 0.f, 4.f};
			}
			s.UpdateVoices(.016f, 1, false);
			Check(std::ranges::all_of(s.voices, [](auto& v) { return v.player != nullptr; }), "Benchmark voices missing");
			Check(Render(s, 32) > 0, "Empty benchmark output");
			std::vector<double> times;
			float buffer[1024];
			for (int i = 0; i < 300; ++i)
			{
				auto start = std::chrono::steady_clock::now();
				s.backend.Render(buffer, 512);
				times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
			}
			std::sort(times.begin(), times.end());
			double deadline = 512000. / s.backend.rate;
			printf("%d,%.4f,%.4f,%.4f,%.4f,%d\n", count, std::accumulate(times.begin(), times.end(), 0.) / times.size(),
				times[150], times[296], deadline, int(std::count_if(times.begin(), times.end(), [&](double t) { return t > deadline; })));
		}
	}
}

std::string AudioTestSignal()
{
	return Signal();
}

int AudioTest(bool benchmark)
{
	auto folder = fs::temp_directory_path() / ("LightsteamAudio-" + LS_UUID::Generate());
	auto start = fs::current_path();
	int result = EXIT_FAILURE;
	try
	{
		auto signal = Signal();
		GameFiles::Write(folder / "Audio/test.wav", signal);
		fs::current_path(folder);
		auto info = Audio::Inspect("Audio/test.wav", 512);
		Check(info.seconds == 1 && info.channels == 1 && info.rate == 48000 && info.peaks.size() == 512, "WAV waveform");
		auto* resources = ResourceProperties::Instance();
		auto* clip = new ResourceAudioClip("aa");
		resources->resources["aa"] = clip;
		clip->SetAssetsFile("Audio/test.wav");
		clip->settings["seconds"] = 1;
		if (benchmark) Benchmark(*clip);
		else
		{
			Verify(*clip, false);
			// "senal.wav" with an accent, in UTF-8. The package tests below reuse the plain name.
			const std::string accented = "Audio/se\xC3\xB1" "al.wav";
			GameFiles::Write(fs::path(reinterpret_cast<const char8_t*>(accented.c_str())), signal);
			Check(Audio::Inspect(accented).seconds == 1, "Accented file name");
			clip->SetAssetsFile(accented);
			Verify(*clip, false);
			VerifyPlaylist();
			VerifyScene();
			VerifyEvents();
			if (SDL_getenv_unsafe("LIGHTSTEAM_AUDIO_DEVICE_TEST")) VerifyDevice(*clip);
			Check(PHYSFS_init(nullptr) != 0, "PhysFS startup");
			for (bool packed : {false, true})
			{
				GameArchive archive("Game_Data", packed);
				archive.Add("Audio/test.wav", signal);
				if (packed) archive.Finish();
				auto path = packed ? "Game_Data/Resources.pak" : "Game_Data";
				Check(PHYSFS_mount(path, nullptr, 1) != 0, "Audio archive mount");
				clip->SetAssetsFile("");
				clip->SetProjectFile("Audio/test.wav");
				Verify(*clip, true);
				Check(PHYSFS_unmount(path) != 0, "Leaked audio stream");
			}
			if (auto* directory = SDL_getenv_unsafe("LIGHTSTEAM_AUDIO_FIXTURES")) VerifyCodecs(*clip, directory);
			puts("PASS audio waveform, accented paths, DSP, listener sides, world time, events, snapshots, voice limits, streaming and both package modes");
		}
		result = EXIT_SUCCESS;
	}
	catch (const std::exception& e)
	{
		fprintf(stderr, "Audio test failed: %s\n", e.what());
	}
	if (PHYSFS_isInit()) PHYSFS_deinit();
	ResourceProperties::Delete();
	fs::current_path(start);
	std::error_code error;
	fs::remove_all(folder, error);
	return result;
}
