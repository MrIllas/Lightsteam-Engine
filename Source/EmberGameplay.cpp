#define NOMINMAX
#include "EmberGameplay.h"
#include "EmberMedia.h"
#include "EmberPreview.h"
#include "GameTime.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>

namespace Ember
{
	namespace
	{
		constexpr size_t maxBytes = 32 * 1024 * 1024 * 4;
		constexpr int maxSide = 16384;
	}

	struct GameplayFeed::Header
	{
		std::atomic<uint64_t> request, version;
		int width, height;
		float seconds;
	};

	static_assert(std::atomic<uint64_t>::is_always_lock_free);

	GameplayFeed::GameplayFeed() = default;

	GameplayFeed::~GameplayFeed()
	{
		if (header)
			UnmapViewOfFile(header);
		if (mapping)
			CloseHandle(mapping);
	}

	void GameplayFeed::Create()
	{
		HANDLE handle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE | SEC_RESERVE, 0,
			DWORD(sizeof(Header) + maxBytes), nullptr);
		if (!handle)
			return;
		Attach(reinterpret_cast<uintptr_t>(handle));
		if (header && VirtualAlloc(header, sizeof(Header), MEM_COMMIT, PAGE_READWRITE))
			new (header) Header{};
		else if (header)
		{
			UnmapViewOfFile(header);
			header = nullptr;
		}
	}

	uintptr_t GameplayFeed::Share(void* process) const
	{
		HANDLE duplicate = nullptr;
		if (header)
			DuplicateHandle(GetCurrentProcess(), mapping, process, &duplicate, FILE_MAP_WRITE | FILE_MAP_READ, FALSE, 0);
		return reinterpret_cast<uintptr_t>(duplicate);
	}

	void GameplayFeed::Attach(uintptr_t handle)
	{
		mapping = reinterpret_cast<HANDLE>(handle);
		if (mapping)
			header = static_cast<Header*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, 0));
	}

	void GameplayFeed::Request(int width, int height, int fps)
	{
		if (!header)
			return;
		width = std::clamp(width, 0, maxSide);
		height = std::clamp(height, 0, maxSide);
		const size_t bytes = std::min(maxBytes, size_t(width) * height * 4);
		if (bytes > capacity && VirtualAlloc(header, sizeof(Header) + bytes, MEM_COMMIT, PAGE_READWRITE))
			capacity = bytes;
		uint64_t request = 0;
		if (bytes && bytes <= capacity)
			request = width | (uint64_t(height) << 16) | (uint64_t(fps) << 32);
		requestedWidth = width;
		requestedHeight = height;
		if (request != header->request.load())
			header->request.store(request);
	}

	bool GameplayFeed::Read(Picture& image, float& seconds)
	{
		if (!header)
			return false;
		const uint64_t version = header->version.load();
		if (version == sequence || (version & 1))
			return false;
		// Treat all worker data as untrusted. Bound the copy using our own committed extent.
		const int w = header->width;
		const int h = header->height;
		const float time = header->seconds;
		if (w <= 0 || h <= 0 || w > requestedWidth || h > requestedHeight || size_t(w) * h * 4 > capacity || !std::isfinite(time))
			return false;
		image.rgba.resize(size_t(w) * h * 4);
		memcpy(image.rgba.data(), header + 1, image.rgba.size());
		std::atomic_thread_fence(std::memory_order_seq_cst);
		if (header->version.load() != version)
			return false;
		sequence = version;
		image.width = w;
		image.height = h;
		seconds = time;
		return true;
	}

	void GameplayFeed::Sample(Application& app, bool advanced, bool last)
	{
		if (!header)
			return;
		const uint64_t request = header->request.load();
		const bool changed = previousRequest != request;
		previousRequest = request;
		if (!request || (!advanced && !changed))
			return;
		const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
		if (!changed && !last && now < next)
			return;
		const int fps = int(request >> 32);
		next = now;
		if (fps > 0)
			next += std::chrono::microseconds(1000000 / fps);

		try
		{
			const Picture frame = CapturePlay(app, {});
			if (frame.width <= 0 || frame.height <= 0 || frame.width > maxSide || frame.height > maxSide ||
				frame.rgba.size() != size_t(frame.width) * frame.height * 4)
				return;
			const double scale = std::min({1.0, double(request & 65535) / frame.width,
				double((request >> 16) & 65535) / frame.height, std::sqrt(double(maxBytes) / frame.rgba.size())});
			const int w = std::max(1, int(frame.width * scale));
			const int h = std::max(1, int(frame.height * scale));
			if (size_t(w) * h * 4 > maxBytes || header->request.load() != request)
				return;
			// Odd versions are being written. The editor drops overlapping reads instead of blocking Play.
			header->version.fetch_add(1);
			header->seconds = float(GameTime::GetElapsed());
			header->width = w;
			header->height = h;
			uint8_t* pixels = reinterpret_cast<uint8_t*>(header + 1);
			if (w == frame.width && h == frame.height)
				memcpy(pixels, frame.rgba.data(), frame.rgba.size());
			else
			{
				for (int y = 0; y < h; ++y)
				{
					const size_t row = size_t((y * 2 + 1) * frame.height / (h * 2)) * frame.width;
					for (int x = 0; x < w; ++x)
					{
						const int column = (x * 2 + 1) * frame.width / (w * 2);
						memcpy(pixels, frame.rgba.data() + (row + column) * 4, 4);
						pixels += 4;
					}
				}
			}
			header->version.fetch_add(1);
		}
		catch (const std::exception&)
		{
			// An unavailable Game camera must not change the result of a gameplay check.
		}
	}
}
