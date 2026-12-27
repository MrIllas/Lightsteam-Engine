#pragma once

#include "Graphics.h"

namespace Graphics
{
	// Restrict a full-size camera projection to one pixel in a private attachment.
	void BeginPick(int x, int y, int width, int height);
	Handle EndPick();
	bool PickResult(Handle pending, uint32_t& rgba);
}
