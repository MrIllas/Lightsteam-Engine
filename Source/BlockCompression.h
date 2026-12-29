#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace BlockCompression
{
	// A borrowed view of the engine's BC1 or BC3 DDS. The complete chain is
	// encoded in GPU row order to preserve partial blocks on odd-sized mips.
	struct Image
	{
		int width, height;
		bool bc3, linear;
		size_t baseBytes;
		std::string_view blocks;
	};

	bool IsCompressed(std::string_view bytes);
	Image Validate(std::string_view bytes);
	std::string Encode(int width, int height, std::string_view topDownRgbaMips, bool linear, float cutoff);
	std::vector<uint8_t> Decode(const Image& image, bool mipmaps, bool topDown);
}
