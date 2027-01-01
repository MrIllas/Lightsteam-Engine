#include "BlockCompression.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <execution>
#include <numeric>
#include <stdexcept>

namespace
{
	using Header = std::array<uint32_t, 32>;
	using Pixel = std::array<uint8_t, 4>;
	using Block = std::array<Pixel, 16>;
	constexpr uint32_t tag = 0x4342534c; // LSBC
	constexpr uint32_t dxt1 = 0x31545844;
	constexpr uint32_t dxt5 = 0x35545844;
	static_assert(sizeof(Header) == 128);

	int Next(int n)
	{
		return std::max(1, n / 2);
	}

	size_t BlockBytes(int width, int height, bool bc3)
	{
		return size_t((width + 3) / 4) * ((height + 3) / 4) * (bc3 ? 16 : 8);
	}

	struct Layout
	{
		uint32_t levels = 0;
		size_t rgbaBytes = 0;
		size_t blockBytes = 0;
	};

	Layout Measure(int width, int height, bool bc3)
	{
		if (width < 1 || height < 1 || uint64_t(width) * height > UINT32_MAX / 4)
			throw std::runtime_error("Invalid BC texture extent");
		Layout result;
		for (;;)
		{
			++result.levels;
			result.rgbaBytes += size_t(width) * height * 4;
			result.blockBytes += BlockBytes(width, height, bc3);
			if (width == 1 && height == 1)
				break;
			width = Next(width);
			height = Next(height);
		}
		if (result.blockBytes > INT32_MAX - sizeof(Header) || result.rgbaBytes > INT32_MAX)
			throw std::runtime_error("BC texture or its RGBA fallback exceeds the project size limit");
		return result;
	}

	Header MakeHeader(int width, int height, bool bc3, bool linear, uint32_t levels)
	{
		return {0x20534444, 124, 0xa1007, uint32_t(height), uint32_t(width), uint32_t(BlockBytes(width, height, bc3)), 0, levels, tag,
			uint32_t(linear), 0, 0, 0, 0, 0, 0, 0, 0, 0, 32, 4, bc3 ? dxt5 : dxt1, 0, 0, 0, 0, 0, 0x401008, 0, 0, 0, 0};
	}

	uint16_t Pack(const Pixel& pixel)
	{
		int r = (pixel[0] * 31 + 127) / 255;
		int g = (pixel[1] * 63 + 127) / 255;
		int b = (pixel[2] * 31 + 127) / 255;
		return uint16_t(r << 11 | g << 5 | b);
	}

	Pixel Expand(uint16_t packed)
	{
		int r = packed >> 11, g = packed >> 5 & 63, b = packed & 31;
		return {uint8_t(r << 3 | r >> 2), uint8_t(g << 2 | g >> 4), uint8_t(b << 3 | b >> 2), 255};
	}

	std::array<Pixel, 4> Colors(uint16_t first, uint16_t second)
	{
		std::array<unsigned char, 4> a = Expand(first), b = Expand(second);
		std::array<unsigned char, 4> c = a, d = b;
		for (int k = 0; k < 3; ++k)
		{
			c[k] = uint8_t((2 * a[k] + b[k]) / 3);
			d[k] = uint8_t((a[k] + 2 * b[k]) / 3);
		}
		return {a, b, c, d};
	}

	std::array<uint8_t, 8> Alphas(uint8_t high, uint8_t low)
	{
		std::array<uint8_t, 8> values{high, low};
		if (high > low)
		{
			for (int i = 1; i < 7; ++i)
				values[i + 1] = uint8_t(((7 - i) * high + i * low) / 7);
		}
		else
		{
			for (int i = 1; i < 5; ++i)
				values[i + 1] = uint8_t(((5 - i) * high + i * low) / 5);
			values[7] = 255;
		}
		return values;
	}

	int Distance(const Pixel& a, const Pixel& b)
	{
		int r = a[0] - b[0], g = a[1] - b[1], bDelta = a[2] - b[2];
		return r * r + g * g + bDelta * bDelta;
	}

	uint64_t EncodeColors(const Block& pixels)
	{
		// Choose actual endpoint colors. A component-wise box can introduce
		// colors absent from the source, particularly on red to green edges.
		int longest = 0;
		uint16_t a = Pack(pixels[0]), b = a;
		for (int i = 0; i < 16; ++i)
		{
			for (int j = 0; j < i; ++j)
			{
				int length = Distance(pixels[i], pixels[j]);
				if (length <= longest)
					continue;
				longest = length;
				a = Pack(pixels[i]);
				b = Pack(pixels[j]);
			}
		}
		if (a < b)
			std::swap(a, b);
		// Force the opaque four-color mode even on a flat 1 x 1 mip.
		if (a == b)
		{
			if (a < UINT16_MAX)
				++a;
			else
				--b;
		}
		const std::array<std::array<unsigned char, 4>, 4> colors = Colors(a, b);
		uint64_t bits = a | uint64_t(b) << 16;
		for (int i = 0; i < 16; ++i)
		{
			int best = 0;
			for (int j = 1; j < 4; ++j)
				if (Distance(pixels[i], colors[j]) < Distance(pixels[i], colors[best]))
					best = j;
			bits |= uint64_t(best) << (32 + 2 * i);
		}
		return bits;
	}

	uint64_t EncodeAlphas(const Block& pixels, int cutoff)
	{
		uint8_t high = 0, low = 255;
		for (const std::array<unsigned char, 4>& pixel : pixels)
		{
			high = std::max(high, pixel[3]);
			low = std::min(low, pixel[3]);
		}
		const std::array<unsigned char, 8> values = Alphas(high, low);
		uint64_t bits = high | uint64_t(low) << 8;
		for (int i = 0; i < 16; ++i)
		{
			int alpha = pixels[i][3];
			int best = alpha >= cutoff ? 0 : 1;
			for (int j = 0; j < 8; ++j)
			{
				// Keep cutout coverage from the baked mip, allowing for the
				// hardware's rounding of interpolated alpha values.
				if ((alpha >= cutoff) != (values[j] >= cutoff))
					continue;
				if (cutoff && j >= 2 && std::abs(int(values[j]) - cutoff) <= 1)
					continue;
				if (std::abs(values[j] - alpha) < std::abs(values[best] - alpha))
					best = j;
			}
			bits |= uint64_t(best) << (16 + 3 * i);
		}
		return bits;
	}

	void EncodeLevel(const char* rgba, int width, int height, bool bc3, int cutoff, char* output)
	{
		const int columns = (width + 3) / 4;
		std::vector<int> rows((height + 3) / 4);
		std::iota(rows.begin(), rows.end(), 0);
		std::for_each(std::execution::par, rows.begin(), rows.end(), [&](int row)
		{
			for (int column = 0; column < columns; ++column)
			{
				Block pixels;
				for (int i = 0; i < 16; ++i)
				{
					int x = std::min(width - 1, column * 4 + i % 4);
					int y = std::max(0, height - 1 - row * 4 - i / 4);
					memcpy(pixels[i].data(), rgba + (size_t(y) * width + x) * 4, 4);
				}
				char* dst = output + (size_t(row) * columns + column) * (bc3 ? 16 : 8);
				if (bc3)
				{
					uint64_t alpha = EncodeAlphas(pixels, cutoff);
					memcpy(dst, &alpha, 8);
					dst += 8;
				}
				uint64_t color = EncodeColors(pixels);
				memcpy(dst, &color, 8);
			}
		});
	}

	void DecodeBlock(const char* block, bool bc3, Block& pixels)
	{
		uint64_t alpha = 255;
		if (bc3)
		{
			memcpy(&alpha, block, 8);
			block += 8;
		}
		uint64_t color;
		memcpy(&color, block, 8);
		std::array<std::array<unsigned char, 4>, 4> colors = Colors(uint16_t(color), uint16_t(color >> 16));
		std::array<unsigned char, 8> values = Alphas(uint8_t(alpha), uint8_t(alpha >> 8));
		color >>= 32;
		alpha >>= 16;
		for (std::array<unsigned char, 4>& pixel : pixels)
		{
			pixel = colors[color & 3];
			pixel[3] = values[alpha & 7];
			color >>= 2;
			alpha >>= 3;
		}
	}
}

bool BlockCompression::IsCompressed(std::string_view bytes)
{
	return bytes.size() >= 36 && bytes.starts_with("DDS ") && bytes.substr(32, 4) == "LSBC";
}

BlockCompression::Image BlockCompression::Validate(std::string_view bytes)
{
	if (!IsCompressed(bytes) || bytes.size() < sizeof(Header))
		throw std::runtime_error("Invalid BC texture header");
	Header header;
	memcpy(header.data(), bytes.data(), sizeof(header));
	const int width = int(header[4]), height = int(header[3]);
	const bool bc3 = header[21] == dxt5;
	const bool linear = header[9] != 0;
	const Layout layout = Measure(width, height, bc3);
	if (header != MakeHeader(width, height, bc3, linear, layout.levels) || bytes.size() != sizeof(Header) + layout.blockBytes)
		throw std::runtime_error("Invalid BC format, extent or mip chain length");
	return {width, height, bc3, linear, BlockBytes(width, height, bc3), bytes.substr(sizeof(Header))};
}

std::string BlockCompression::Encode(int width, int height, std::string_view rgba, bool linear, float cutoff)
{
	if (!(cutoff >= 0 && cutoff <= 1))
		throw std::runtime_error("Invalid BC alpha cutoff");
	if (Measure(width, height, false).rgbaBytes != rgba.size())
		throw std::runtime_error("Incomplete RGBA mip chain");
	bool bc3 = cutoff > 0;
	for (size_t i = 3; !bc3 && i < rgba.size(); i += 4)
		bc3 = uint8_t(rgba[i]) != 255;
	const Layout layout = Measure(width, height, bc3);
	const std::array<unsigned int, 32> header = MakeHeader(width, height, bc3, linear, layout.levels);
	std::string bytes(sizeof(header) + layout.blockBytes, 0);
	memcpy(bytes.data(), header.data(), sizeof(header));
	size_t cursor = sizeof(header);
	for (uint32_t mip = 0; mip < layout.levels; ++mip)
	{
		EncodeLevel(rgba.data(), width, height, bc3, int(std::ceil(cutoff * 255)), bytes.data() + cursor);
		rgba.remove_prefix(size_t(width) * height * 4);
		cursor += BlockBytes(width, height, bc3);
		width = Next(width);
		height = Next(height);
	}
	return bytes;
}

std::vector<uint8_t> BlockCompression::Decode(const Image& image, bool mipmaps, bool topDown)
{
	int width = image.width, height = image.height;
	const Layout layout = Measure(width, height, image.bc3);
	if (layout.blockBytes != image.blocks.size())
		throw std::runtime_error("Incomplete BC mip chain");
	std::vector<uint8_t> rgba(mipmaps ? layout.rgbaBytes : size_t(width) * height * 4);
	size_t cursor = 0;
	unsigned char* dst = rgba.data();
	for (uint32_t mip = 0; mip < (mipmaps ? layout.levels : 1u); ++mip)
	{
		for (int row = 0; row < height; row += 4)
		{
			for (int column = 0; column < width; column += 4)
			{
				Block pixels;
				DecodeBlock(image.blocks.data() + cursor, image.bc3, pixels);
				cursor += image.bc3 ? 16 : 8;
				for (int i = 0; i < 16; ++i)
				{
					int x = column + i % 4, y = row + i / 4;
					if (x >= width || y >= height)
						continue;
					if (topDown)
						y = height - 1 - y;
					memcpy(dst + (size_t(y) * width + x) * 4, pixels[i].data(), 4);
				}
			}
		}
		dst += size_t(width) * height * 4;
		width = Next(width);
		height = Next(height);
	}
	return rgba;
}
