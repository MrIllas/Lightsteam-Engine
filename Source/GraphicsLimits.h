#pragma once

#include <cstdint>

namespace Graphics
{
	// Checks material limits including the fixed per-view bindings used by every pipeline.
	void ValidateProgramLimits(uint32_t uniformBytes, uint32_t textures, bool instanced);
	void ValidateTextureGenerator(uint32_t width, uint32_t height);
}
