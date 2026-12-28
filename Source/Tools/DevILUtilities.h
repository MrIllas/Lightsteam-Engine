#pragma once

#include <string>

namespace DevILUtilities
{
	std::string BaseColorPNG(const std::string& encoded);
	std::string BgraPNG(unsigned width, unsigned height, const void* texels);
	std::string PackMetallicRoughness(const std::string& metallic, const std::string& roughness);
}
