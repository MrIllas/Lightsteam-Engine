#pragma once
#include "../AudioTypes.h"
#include "Miniaudio/miniaudio.h"
#include <atomic>
#include <memory>
#include <vector>

namespace Audio
{
	struct ClipInfo
	{
		int rate = 0, channels = 0;
		double seconds = 0;
		std::vector<float> peaks;
	};

	ClipInfo Inspect(const std::string& path, size_t buckets = 0);
	ma_vfs* ArchiveFiles();

	struct Processor
	{
		int type = 0;
		std::atomic<float> mix{0}, coefficient{0}, feedback{0}, drive{0}, threshold{0}, ratio{0};
		std::atomic<int> delay{0};
		std::vector<float> history;
		size_t head = 0;
		float state[2]{};
		void Set(const Json& effect, int rate);
		void Process(float* output, size_t frames);
	};

	struct Rack
	{
		ma_node_base base{};
		std::vector<std::unique_ptr<Processor>> effects;
		Json description;
		std::atomic<float> left{0}, right{0}, gain{1}, pan{0};
		bool mono = false, initialized = false;
		~Rack();
		bool Open(ma_engine& engine, const Json& stack, bool forceMono);
		void Connect(ma_node* parent);
		bool Update(const Json& stack, int rate);
	};

	struct Playback
	{
		ma_sound sound{};
		Rack rack;
		bool loaded = false;
		~Playback();
		bool Open(ma_engine& engine, const std::string& file, const Json& options, const Json& effects, bool stream, bool async, double cursor);
	};

	struct Backend
	{
		ma_engine engine{};
		ma_device device{};
		std::atomic<bool> paused{false}, silent{false}, lost{false};
		std::atomic<float> milliseconds{0};
		std::atomic<unsigned> overruns{0};
		bool initialized = false, connected = false;
		int rate = 48000, buffer = 512;
		double fraction = 0;
		~Backend();
		bool Open(const Json& config, bool packed);
		bool Connect();
		void Disconnect();
		void Advance(double seconds);
		void Render(float* samples, unsigned frames);
	};
}
