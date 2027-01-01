#include "DevILUtilities.h"
#include "DevIL/include/il.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace
{
	struct Image
	{
		std::lock_guard<std::mutex> lock{DevILUtilities::imageMutex};
		ILuint id = 0;
		Image()
		{
			ilPushAttrib(IL_ORIGIN_BIT);
			ilGenImages(1, &id);
			ilBindImage(id);
			ilEnable(IL_ORIGIN_SET);
			ilOriginFunc(IL_ORIGIN_UPPER_LEFT);
		}
		~Image()
		{
			ilDeleteImages(1, &id);
			ilPopAttrib();
		}
	};

	void CheckSize(unsigned width, unsigned height)
	{
		if (!width || !height || size_t(width) * height > 33554432)
			throw std::runtime_error("Invalid material texture dimensions");
	}

	void Load(const std::string& encoded)
	{
		if (encoded.empty() || encoded.size() > 128u * 1024 * 1024)
			throw std::runtime_error("Invalid material texture size");
		if (!ilLoadL(IL_TYPE_UNKNOWN, encoded.data(), ILuint(encoded.size())))
			throw std::runtime_error("Cannot decode material texture");
		CheckSize(ilGetInteger(IL_IMAGE_WIDTH), ilGetInteger(IL_IMAGE_HEIGHT));
		if (!ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE))
			throw std::runtime_error("Cannot convert material texture");
	}

	std::string SavePNG(bool raw)
	{
		// DevIL creates raw images bottom-up even when file decoding was set to
		// top-down. Our BGRA texels and packed channels are both top-down.
		if (raw && ilGetInteger(IL_IMAGE_ORIGIN) == IL_ORIGIN_LOWER_LEFT)
		{
			const int stride = ilGetInteger(IL_IMAGE_WIDTH) * 4;
			const int height = ilGetInteger(IL_IMAGE_HEIGHT);
			unsigned char* data = ilGetData();
			for (int y = 0; y < height / 2; ++y)
				std::swap_ranges(data + y * stride, data + (y + 1) * stride, data + (height - 1 - y) * stride);
		}
		const ILuint count = ilSaveL(IL_PNG, nullptr, 0);
		std::string bytes(count, '\0');
		if (!count || ilSaveL(IL_PNG, bytes.data(), count) != count)
			throw std::runtime_error("Cannot encode material PNG");
		return bytes;
	}

	struct Channel
	{
		int width = 0;
		int height = 0;
		std::vector<ILubyte> values;

		explicit Channel(const std::string& encoded)
		{
			if (encoded.empty())
				return;
			Image image;
			Load(encoded);
			width = ilGetInteger(IL_IMAGE_WIDTH);
			height = ilGetInteger(IL_IMAGE_HEIGHT);
			unsigned char* data = ilGetData();
			values.resize(size_t(width) * height);
			for (size_t i = 0; i < values.size(); ++i)
				values[i] = data[4 * i];
		}

		ILubyte Sample(int x, int y, int targetWidth, int targetHeight) const
		{
			if (values.empty())
				return 255;
			if (width == targetWidth && height == targetHeight)
				return values[y * width + x];
			const float u = std::clamp((x + .5f) * width / targetWidth - .5f, 0.f, float(width - 1));
			const float v = std::clamp((y + .5f) * height / targetHeight - .5f, 0.f, float(height - 1));
			const int x0 = int(u), y0 = int(v);
			const int x1 = (std::min)(x0 + 1, width - 1);
			const int y1 = (std::min)(y0 + 1, height - 1);
			float a = std::lerp(float(values[y0 * width + x0]), float(values[y0 * width + x1]), u - x0);
			float b = std::lerp(float(values[y1 * width + x0]), float(values[y1 * width + x1]), u - x0);
			return ILubyte(std::lerp(a, b, v - y0) + .5f);
		}
	};
}

std::string DevILUtilities::BaseColorPNG(const std::string& encoded)
{
	Image image;
	Load(encoded);
	if (encoded.starts_with("\x89PNG\r\n\x1a\n"))
		return encoded;
	return SavePNG(false);
}

std::string DevILUtilities::BgraPNG(unsigned width, unsigned height, const void* texels)
{
	CheckSize(width, height);
	Image image;
	if (!texels || !ilTexImage(width, height, 1, 4, IL_BGRA, IL_UNSIGNED_BYTE, const_cast<void*>(texels)) ||
		!ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE))
		throw std::runtime_error("Invalid embedded texture");
	return SavePNG(true);
}

std::string DevILUtilities::PackMetallicRoughness(const std::string& metallic, const std::string& roughness)
{
	const Channel metal(metallic), rough(roughness);
	const int width = (std::max)(metal.width, rough.width);
	const int height = (std::max)(metal.height, rough.height);
	CheckSize(width, height);
	std::vector<ILubyte> pixels(size_t(width) * height * 4, 255);
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const int offset = 4 * (y * width + x);
			pixels[offset + 1] = rough.Sample(x, y, width, height);
			pixels[offset + 2] = metal.Sample(x, y, width, height);
		}
	}
	Image image;
	if (!ilTexImage(width, height, 1, 4, IL_RGBA, IL_UNSIGNED_BYTE, pixels.data()))
		throw std::runtime_error("Cannot pack material maps");
	return SavePNG(true);
}
