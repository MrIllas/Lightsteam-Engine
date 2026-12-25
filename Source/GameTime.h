#pragma once

#include <cstdint>

struct WorldTime
{
	static constexpr double fixedDeltaTime = 1.0 / 60;
	static constexpr int maxSteps = 8;
	static constexpr float maxScale = 10;

	static const WorldTime& Get();
	static void SetScale(float scale);
	static void Resume();
	static float RequestedScale();

	double elapsed = 0;
	double delta = 0;
	double droppedTime = 0;
	double interpolation = 1;
	int64_t fixedStepCount = 0;
	int frameCount = 0;
	int steps = 0;
	float scale = 1;

private:
	friend struct GameTime;
	void Advance(double seconds, bool tick);
	double remainder = 0;
	float requestedScale = 1;
	float resumeScale = 1;
};

struct GameTime
{
	static float RenderTime();
	static void SampleRenderTime();
	struct PreviewTime
	{
		explicit PreviewTime(float seconds);
		~PreviewTime();
		float saved;
	};

	static void Play();
	static void Stop();
	static void Pause();
	static void Unpause();
	static void Tick();
	static bool ConsumeFrame();
	static void SampleFrame(double seconds);
	static void Update(double seconds);

	static bool IsStopped();
	static bool IsPaused();
	static int GetFrameCount();
	static double GetElapsed();
	static float GetDeltaTime();

private:
	static void Advance(double seconds, bool tick);
};
