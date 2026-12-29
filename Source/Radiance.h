#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <cstdint>

namespace Radiance
{
	bool IsSource(std::string_view path);
	// Bake RGBE into the linear environment mip chain, counting over-range source pixels.
	std::string Encode(std::string_view source, size_t& clipped);
	void Validate(std::string_view bytes);
	std::pair<int, int> Dimensions(std::string_view header, size_t fileSize);
	void PreviewPixel(const float* color, uint8_t* output);
}
