#include "DevILUtilities.h"
#include "DevIL/include/il.h"
#include <stdexcept>

namespace
{
	struct Image
	{
		ILuint id = 0;
		Image()
		{
			ilPushAttrib(IL_ORIGIN_BIT);
			ilGenImages(1, &id);
			ilBindImage(id);
		}
		~Image()
		{
			ilDeleteImages(1, &id);
			ilPopAttrib();
		}
	};
}

std::string DevILUtilities::BaseColorPNG(const std::string& encoded)
{
	if (encoded.empty() || encoded.size() > 128u * 1024 * 1024)
		throw std::runtime_error("Invalid base color texture size");
	Image image;
	ilEnable(IL_ORIGIN_SET);
	ilOriginFunc(IL_ORIGIN_UPPER_LEFT);
	if (!ilLoadL(IL_TYPE_UNKNOWN, encoded.data(), ILuint(encoded.size())))
		throw std::runtime_error("Cannot decode glTF base color");
	int width = ilGetInteger(IL_IMAGE_WIDTH);
	int height = ilGetInteger(IL_IMAGE_HEIGHT);
	if (width < 1 || height < 1 || size_t(width) * height > 33554432)
		throw std::runtime_error("Invalid base color texture dimensions");
	if (encoded.starts_with("\x89PNG\r\n\x1a\n")) return encoded;
	if (!ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE)) throw std::runtime_error("Cannot convert glTF base color");
	auto count = ilSaveL(IL_PNG, nullptr, 0);
	std::string bytes(count, '\0');
	if (!count || ilSaveL(IL_PNG, bytes.data(), count) != count) throw std::runtime_error("Cannot encode base color PNG");
	return bytes;
}
