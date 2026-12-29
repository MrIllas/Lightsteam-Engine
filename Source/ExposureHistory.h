#pragma once

#include <cstdint>

// One metering value per persistent camera. Temporary lenses start with no history.
struct ExposureHistory
{
	ExposureHistory() = default;
	ExposureHistory(const ExposureHistory&) = delete;
	ExposureHistory& operator=(const ExposureHistory&) = delete;
	~ExposureHistory();
	void Reset();

	uint32_t texture = 0;
	float rate = 3.f;
	float delta = 0.f;
	bool active = false;
};
