#include "Globals.h"
#include "LibraryThumbnails.h"
#include "GameConfig.h"
#include "ProjectCatalog.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include "Radiance.h"
#include <fstream>
#include "DevIL/include/il.h"
#include "DevIL/include/ilu.h"
#include "ImGui/imgui.h"
#include <algorithm>

namespace
{
	// Account in 128 x 128 RGBA slots. A 256 px preview consumes four slots.
	constexpr size_t cacheLimit = 256;
	constexpr int uploadsPerFrame = 2;

	size_t Slots(int resolution)
	{
		return resolution > 128 ? 4 : 1;
	}

	// DevIL's origin and filter are shared with the engine's texture importer.
	struct PreviewImage
	{
		ILuint image = 0;
		ILint filter = iluGetInteger(ILU_FILTER);

		PreviewImage()
		{
			ilPushAttrib(IL_ORIGIN_BIT);
			ilEnable(IL_ORIGIN_SET);
			ilOriginFunc(IL_ORIGIN_UPPER_LEFT);
			ilGenImages(1, &image);
			ilBindImage(image);
		}

		~PreviewImage()
		{
			ilDeleteImages(1, &image);
			iluImageParameter(ILU_FILTER, filter);
			ilPopAttrib();
		}
	};

	// Sample the base level directly. Import mips contain prefiltered lighting,
	// and loading a full floating-point panorama here can exceed the preview budget.
	LibraryThumbnails::Preview LoadRadiancePreview(const std::string& path, int resolution)
	{
		std::ifstream file(path, std::ios::binary | std::ios::ate);
		const auto size = file.tellg();
		if (size < 128) return {};
		file.seekg(0);
		std::string header(128, 0);
		if (!file.read(header.data(), header.size())) return {};
		const auto [width, height] = Radiance::Dimensions(header, size_t(size));
		const int w = std::min(resolution, width), h = w / 2;
		std::vector<float> row(width * 4);
		std::vector<uint8_t> pixels(w * h * 4);
		for (int y = 0; y < h; ++y)
		{
			int sy = (2 * y + 1) * height / (2 * h);
			file.seekg(128 + std::streamoff(sy) * width * 16);
			if (!file.read(reinterpret_cast<char*>(row.data()), std::streamsize(width) * 16)) return {};
			for (int x = 0; x < w; ++x)
			{
				int sx = (2 * x + 1) * width / (2 * w);
				Radiance::PreviewPixel(row.data() + 4 * sx, pixels.data() + 4 * (y * w + x));
			}
		}
		return {Graphics::CreateTexture(w, h, pixels.data()), w, h, false, width, height};
	}

	LibraryThumbnails::Preview LoadPreview(const std::filesystem::path& path, int previewSize)
	{
		const auto bytes = GameFiles::Read(path);
		PreviewImage image;
		if (bytes.empty() || !ilLoadL(IL_TYPE_UNKNOWN, bytes.data(), static_cast<ILuint>(bytes.size())) ||
			!ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE)) return {};

		int width = ilGetInteger(IL_IMAGE_WIDTH);
		int height = ilGetInteger(IL_IMAGE_HEIGHT);
		int originalWidth = width, originalHeight = height;
		if (width <= 0 || height <= 0) return {};
		const int longest = std::max(width, height);
		if (longest > previewSize)
		{
			width = std::max(1, width * previewSize / longest);
			height = std::max(1, height * previewSize / longest);
			iluImageParameter(ILU_FILTER, ILU_BILINEAR);
			if (!iluScale(width, height, 1)) return {};
		}
		return {Graphics::CreateTexture(width, height, ilGetData()), width, height, false, originalWidth, originalHeight};
	}
}

void LibraryThumbnails::BeginFrame()
{
	++frame;
	remaining = uploadsPerFrame;
}

LibraryThumbnails::Preview LibraryThumbnails::Get(ResourceTexture& resource, float displaySize)
{
	const bool radiance = Radiance::IsSource(resource.GetAssetsFile());
	if (resource.texture && !radiance)
	{
		const auto& texture = resource.texture->texture;
		if (texture.w && texture.h && Graphics::IsTexture(texture.id))
		{
			return {texture.id, static_cast<int>(texture.w), static_cast<int>(texture.h), true};
		}
	}

	const auto id = resource.GetUUID();
	const int resolution = displaySize > 128 ? 256 : 128;
	const double now = ImGui::GetTime();
	auto found = cache.find(id);
	if (found != cache.end())
	{
		auto& entry = found->second;
		if (entry.lastUsed == frame) return entry.preview;
		entry.lastUsed = frame;
		if (!remaining || (entry.resolution >= resolution && now < entry.checkAfter))
		{
			return entry.preview;
		}
	}
	if (!remaining) return {};

	const auto path = Projects::FromUtf8(resource.GetAssetsFile());
	std::error_code error;
	const auto modified = std::filesystem::last_write_time(path, error);
	if (found != cache.end() && found->second.resolution >= resolution && found->second.modified == modified)
	{
		found->second.checkAfter = now + 1;
		return found->second.preview;
	}

	Remove(id);
	while (usedSlots + Slots(resolution) > cacheLimit)
	{
		const auto oldest = std::ranges::min_element(cache, {}, [](const auto& pair) { return pair.second.lastUsed; });
		// Never evict a texture referenced by this frame's draw list.
		if (oldest->second.lastUsed == frame) return {};
		Remove(oldest->first);
	}

	--remaining;
	// Cache failures too, until the source changes.
	auto& entry = cache[id];
	entry.resolution = resolution;
	usedSlots += Slots(resolution);
	entry.lastUsed = frame;
	entry.modified = modified;
	entry.checkAfter = now + 1;
	try
	{
		if (!error && radiance) entry.preview = LoadRadiancePreview(resource.GetProjectFile(), resolution);
		else if (!error) entry.preview = LoadPreview(path, resolution);
	}
	catch (const std::exception& exception)
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot preview %s: %s", resource.GetAssetsFile().c_str(), exception.what());
	}
	return entry.preview;
}

void LibraryThumbnails::Remove(const std::string& id)
{
	auto it = cache.find(id);
	if (it == cache.end()) return;
	usedSlots -= Slots(it->second.resolution);
	Graphics::Destroy(it->second.preview.handle);
	cache.erase(it);
}

void LibraryThumbnails::Clear()
{
	fonts.Clear();
	for (const auto& [id, entry] : cache)
	{
		Graphics::Destroy(entry.preview.handle);
	}
	cache.clear();
	usedSlots = 0;
}
