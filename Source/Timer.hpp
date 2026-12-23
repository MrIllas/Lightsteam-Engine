#ifndef __TIMER_H__
#define __TIMER_H__

#include "Globals.h"
#include <SDL3/SDL.h>

class Timer
{
private:
	Uint64 mStartTicks = 0;
	Uint64 mElapsedTicks = 0;
	float mDeltaTime = 0;
	float mTimeScale = 0;
	Uint64 lastTime = 0;

public:
	Timer();

	~Timer()
	{
	}

	void Reset();

	float GetDeltaTime();

	void SetTimeScale(float t)
	{
		mTimeScale = t;
	}

	float GetTimeScale()
	{
		return mTimeScale;
	}

	float GetExecuteTime(bool second = false);

	float Update();
};

#endif