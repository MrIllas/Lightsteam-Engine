#pragma once

#include <string_view>
#include <utility>
#include <cstdint>

namespace Radiance
{
	bool IsSource(std::string_view path);
	void Validate(std::string_view bytes);
	std::pair<int, int> Dimensions(std::string_view header, size_t fileSize);
	void PreviewPixel(const float* color, uint8_t* output);
}
