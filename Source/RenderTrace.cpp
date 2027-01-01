#include "RenderTrace.h"
#include <cstdio>

namespace RenderTrace
{
	Timer::~Timer()
	{
		if (start)
			total += SDL_GetTicksNS() - start;
	}

	Scope::~Scope()
	{
		if (start)
		{
			fprintf(stderr, "RENDER1 cpu session=%llu attempt=%llu op=%s start_ns=%llu elapsed_ns=%llu\n", session, attempt, name,
				(unsigned long long)start, (unsigned long long)(SDL_GetTicksNS() - start));
		}
	}
}
