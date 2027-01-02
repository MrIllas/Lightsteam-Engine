#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>

class Application;

namespace Ember
{
	struct Picture;

	// Each isolated Play process gets one anonymous, latest-frame mailbox.
	class GameplayFeed
	{
	public:
		GameplayFeed();
		~GameplayFeed();
		GameplayFeed(const GameplayFeed&) = delete;
		GameplayFeed& operator=(const GameplayFeed&) = delete;

		// Editor side. Only the fixed header is committed until a visible tile requests pixels.
		void Create();
		uintptr_t Share(void* process) const;
		void Request(int width, int height, int fps);
		bool Read(Picture& image, float& seconds);

		// Isolated Play side.
		void Attach(uintptr_t handle);
		void Sample(Application& app, bool advanced, bool last);

	private:
		struct Header;
		void* mapping = nullptr;
		Header* header = nullptr;
		size_t capacity = 0;
		int requestedWidth = 0, requestedHeight = 0;
		uint64_t sequence = 0;
		uint64_t previousRequest = 0;
		std::chrono::steady_clock::time_point next;
	};
}
