#include "GameTime.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
	WorldTime world;
	bool stopped = true;
	bool paused = false;
	bool freshFrame = false;
	bool framePending = false;
	double elapsed = 0;
	float delta = 0;
	int frameCount = 0;
	float editorSeconds = 0;
	float renderSeconds = 0;
}

const WorldTime& WorldTime::Get()
{
	return world;
}

void WorldTime::SetScale(float scale)
{
	if (!std::isfinite(scale))
		return;

	world.requestedScale = std::clamp(scale, 0.f, maxScale);
	if (world.requestedScale > 0)
	{
		world.resumeScale = world.requestedScale;
	}
}

void WorldTime::Resume()
{
	SetScale(world.resumeScale);
}

float WorldTime::RequestedScale()
{
	return world.requestedScale;
}

void WorldTime::Advance(double seconds, bool tick)
{
	scale = requestedScale;
	steps = 0;
	delta = 0;
	if (tick)
	{
		delta = fixedDeltaTime;
		steps = 1;
		interpolation = 1;
	}
	else
	{
		if (seconds <= 0 || scale == 0)
			return;

		// Cap new work only. A partial step was already credited to the previous frame.
		const double scaled = std::min(seconds, 0.1) * scale;
		delta = std::min(scaled, maxSteps * fixedDeltaTime);
		droppedTime += seconds * scale - delta;
		remainder += delta;
		while (steps < maxSteps && remainder + 1e-12 >= fixedDeltaTime)
		{
			remainder = std::max(0.0, remainder - fixedDeltaTime);
			++steps;
		}
		interpolation = remainder / fixedDeltaTime;
	}

	++frameCount;
	fixedStepCount += steps;
	elapsed = fixedStepCount * fixedDeltaTime + remainder;
}

void GameTime::SampleRenderTime()
{
	renderSeconds = stopped ? editorSeconds : float(world.elapsed);
}

float GameTime::RenderTime()
{
	return renderSeconds;
}
GameTime::PreviewTime::PreviewTime(float seconds) : saved(renderSeconds)
{
	renderSeconds = seconds;
}
GameTime::PreviewTime::~PreviewTime()
{
	renderSeconds = saved;
}

void GameTime::Play()
{
	stopped = false;
	freshFrame = true;
}

void GameTime::Stop()
{
	stopped = true;
	paused = false;
	framePending = false;
	frameCount = 0;
	delta = 0;
	elapsed = 0;
	world = {};
}

void GameTime::Pause()
{
	paused = true;
}

void GameTime::Unpause()
{
	paused = false;
	freshFrame = true;
}

void GameTime::Tick()
{
	if (!stopped)
		Advance(WorldTime::fixedDeltaTime, true);
}

void GameTime::SampleFrame(double seconds)
{
	// The previous editor frame may include synchronous compilation or time spent paused.
	if (freshFrame && !paused && !stopped)
	{
		seconds = std::min(seconds, WorldTime::fixedDeltaTime);
	}
	Update(seconds);
}

void GameTime::Update(double seconds)
{
	if (!std::isfinite(seconds) || seconds < 0)
		seconds = 0;
	if (stopped)
		editorSeconds += float(seconds);
	if (stopped || paused)
	{
		framePending = false;
		delta = 0;
		world.delta = 0;
		world.steps = 0;
		return;
	}

	freshFrame = false;
	Advance(seconds, false);
}

void GameTime::Advance(double seconds, bool tick)
{
	delta = float(seconds);
	elapsed += seconds;
	++frameCount;
	world.Advance(seconds, tick);
	framePending = true;
}

bool GameTime::ConsumeFrame()
{
	// A game gizmo can defer the simulation until after the editor has handled Pause.
	return std::exchange(framePending, false);
}

bool GameTime::IsStopped()
{
	return stopped;
}

bool GameTime::IsPaused()
{
	return paused;
}

int GameTime::GetFrameCount()
{
	return frameCount;
}

double GameTime::GetElapsed()
{
	return elapsed;
}

float GameTime::GetDeltaTime()
{
	return delta;
}
