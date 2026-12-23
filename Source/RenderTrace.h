#pragma once

#include <SDL3/SDL_timer.h>
#include <cstdint>
#include <cstdio>

namespace RenderTrace
{
	inline bool enabled;
	inline unsigned long long session, attempt, generation;

	struct Counters
	{
		unsigned draws{}, triangles{}, meshBinds{}, pipelineBinds{}, variants{}, probes{}, hits{}, sets{};
		unsigned targets{}, streamWrites{}, candidates{}, visible{}, uploads{};
		unsigned long long uniformBytes{}, uploadBytes{}, streamBytes{};
		unsigned long long waitNs{}, acquireNs{}, submitNs{}, presentNs{}, descriptorsNs{}, pipelineNs{};
	};
	inline Counters counts;

	struct Timer
	{
		unsigned long long& total;
		Uint64 start = enabled ? SDL_GetTicksNS() : 0;
		~Timer();
	};

	struct Scope
	{
		const char* name;
		Uint64 start = enabled ? SDL_GetTicksNS() : 0;
		~Scope();
	};
}
