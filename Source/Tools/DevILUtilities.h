#pragma once

#include <mutex>
#include <string>

namespace DevILUtilities
{
	// DevIL's bound image, origin and filter are shared with the Vault preview worker.
	inline std::mutex imageMutex;
	std::string BaseColorPNG(const std::string& encoded);
	std::string BgraPNG(unsigned width, unsigned height, const void* texels);
	std::string PackMetallicRoughness(const std::string& metallic, const std::string& roughness);
}
