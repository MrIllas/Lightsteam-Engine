#include "Timer.hpp"

Timer::Timer()
{
	Reset();
	mTimeScale = 1.0f;
}

void Timer::Reset()
{
	mStartTicks = SDL_GetTicks();
	mElapsedTicks = 0;
	mDeltaTime = 0.0f;
}

float Timer::GetDeltaTime()
{
	Update();
	return mDeltaTime;
}

float Timer::GetExecuteTime(bool second)
{
	if (second)
	{
		return static_cast<float>(SDL_GetTicks() / 1000);
	}

	return static_cast<float>(SDL_GetTicks());
}

float Timer::Update()
{
	// frame2frame = tiempo que tarda entre ultimo frame hasta este frame en ms
	const Uint64 now = SDL_GetTicks();
	const float frameTime = static_cast<float>(now - lastTime);
	// Reseteamos el ultimo frame para que sea este
	lastTime = now;
	// mElapsedTicks = tiempo que ha pasado desde ultimo reset en ms
	mElapsedTicks = now - mStartTicks;
	// mElapsedTicks = tiempo que ha pasado desde ultimo reset en segundo
	mDeltaTime = static_cast<float>(mElapsedTicks) * 0.001f;
	// retornar frame2frame en segundo
	return (frameTime * 0.001f);
}
