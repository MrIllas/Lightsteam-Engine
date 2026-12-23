#include "GameTime.h"

namespace {
bool freshFrame = false;
float editorSeconds=0, renderSeconds=0;
}

void GameTime::SampleRenderTime() { renderSeconds=isStopped?editorSeconds:GameTimeSinceStart; }
float GameTime::RenderTime() { return renderSeconds; }
GameTime::PreviewTime::PreviewTime(float seconds) : saved(renderSeconds) { renderSeconds=seconds; }
GameTime::PreviewTime::~PreviewTime() { renderSeconds=saved; }
bool GameTime::isStopped = true;
bool GameTime::isPaused = false;

float GameTime::frameCount = 0;
float GameTime::timeScale = 1;
float GameTime::GameTimeSinceStart = 0;
float GameTime::GameTimeDeltaTime = 0;
float GameTime::deltaTime = 0;

void GameTime::Play()
{
	isStopped = false;
	freshFrame = true;
}

void GameTime::Stop()
{
	isStopped = true;
	isPaused = false;

	frameCount = 0;
	timeScale = 1;
	deltaTime = 0;
	GameTimeSinceStart = 0;
	GameTimeDeltaTime = 0;
}

void GameTime::Pause()
{
	isPaused = true;
}

void GameTime::Unpause()
{
	isPaused = false;
	freshFrame = true;
}

void GameTime::Tick(float dt)
{
	if (!isStopped)
	{
		deltaTime = dt;
		frameCount++;
		GameTimeDeltaTime = deltaTime;
		GameTimeSinceStart += deltaTime;
	}
}

void GameTime::Update(float dt)
{
    if (isStopped) editorSeconds+=dt;
	if (!isStopped && !isPaused)
	{
        // A synchronous Play compile or an edit made while paused is outside simulation time.
        if (freshFrame && dt>1.f/60) dt=1.f/60;
        freshFrame=false;
		deltaTime = (dt > 0.1f ? 0.1f : dt) * timeScale;
		frameCount++;
		GameTimeDeltaTime = deltaTime;
		GameTimeSinceStart += deltaTime;
	}
	else GameTimeDeltaTime = deltaTime = 0;
}

bool GameTime::IsStopped() { return isStopped; }
bool GameTime::IsPaused() { return isPaused; }

float GameTime::GetFrameCount() { return frameCount; }
float GameTime::GetTimeScale() { return timeScale; }
float GameTime::GetGameTimeSinceStart() { return GameTimeSinceStart; }
float GameTime::GetGameTimeDeltaTime() { return GameTimeDeltaTime; }
float GameTime::GetDeltaTime() { return deltaTime; }