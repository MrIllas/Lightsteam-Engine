#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Graphics
{
	// Checks material limits including the fixed per-view bindings used by every pipeline.
	void ValidateProgramLimits(uint32_t uniformBytes, uint32_t textures, bool instanced);
	void ValidateTextureGenerator(uint32_t width, uint32_t height);

	struct GraphicsMeasurements
	{
		std::map<std::string, std::vector<double>> milliseconds;
		uint64_t peakAllocatedBytes = 0;
		uint64_t peakUploadBytes = 0;
	};
	void BeginMeasurements();
	GraphicsMeasurements EndMeasurements();
}
