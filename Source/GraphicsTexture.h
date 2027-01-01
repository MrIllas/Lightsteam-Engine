#pragma once

#include "Graphics.h"

namespace Graphics
{
	size_t ValidateRadiance(uint32_t width, uint32_t height);

	// Input is a complete linear RGBA32F mip chain. Count is measured in floats.
	Handle CreateRadiance(int width, int height, const float* rgba, size_t count);

	// Input is a tightly packed BC1 or BC3 mip chain. Zero requests RGBA fallback.
	Handle CreateCompressedTexture(
		int width, int height, const void* blocks, size_t byteCount, bool bc3, bool nearest, bool mipmaps, bool linear);
}
