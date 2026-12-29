#pragma once

#include "Graphics.h"
#include <span>

namespace Graphics
{
	// Restrict a full-size camera projection to the requested raster rectangle.
	void BeginPick(int x, int y, int width, int height, int columns, int rows);
	Handle EndPick();
	// Pixels remain valid until the caller destroys the readback handle.
	bool PickResult(Handle pending, std::span<const uint32_t>& pixels);
}
