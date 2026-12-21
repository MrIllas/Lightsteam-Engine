#include "Globals.h"
#include "LibraryThumbnails.h"
#include "GameConfig.h"
#include "ProjectCatalog.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include "DevIL/include/il.h"
#include "DevIL/include/ilu.h"
#include "ImGui/imgui.h"
#include <algorithm>

namespace
{
constexpr int previewSize = 128;
constexpr size_t cacheLimit = 256;
constexpr int uploadsPerFrame = 2;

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

LibraryThumbnails::Preview LoadPreview(const std::filesystem::path& path)
{
	const auto bytes = GameFiles::read(path);
	PreviewImage image;
	if (bytes.empty() || !ilLoadL(IL_TYPE_UNKNOWN, bytes.data(), static_cast<ILuint>(bytes.size())) ||
		!ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE)) return {};

	int width = ilGetInteger(IL_IMAGE_WIDTH);
	int height = ilGetInteger(IL_IMAGE_HEIGHT);
	if (width <= 0 || height <= 0) return {};
	const int longest = std::max(width, height);
	if (longest > previewSize)
	{
		width = std::max(1, width * previewSize / longest);
		height = std::max(1, height * previewSize / longest);
		iluImageParameter(ILU_FILTER, ILU_BILINEAR);
		if (!iluScale(width, height, 1)) return {};
	}
	return { Graphics::createTexture(width, height, ilGetData()), width, height };
}
}

void LibraryThumbnails::BeginFrame()
{
	++frame;
	remaining = uploadsPerFrame;
}

LibraryThumbnails::Preview LibraryThumbnails::Get(ResourceTexture& resource)
{
	if (resource.texture)
	{
		const auto& texture = resource.texture->texture;
		if (texture.w && texture.h && Graphics::isTexture(texture.id))
			return {texture.id, static_cast<int>(texture.w), static_cast<int>(texture.h), true};
	}

	const auto id = resource.GetUUID();
	const double now = ImGui::GetTime();
	auto found = cache.find(id);
	if (found != cache.end())
	{
		found->second.lastUsed = frame;
		if (now < found->second.checkAfter || !remaining) return found->second.preview;
	}
	if (!remaining) return {};

	const auto path = Projects::fromUtf8(resource.GetAssetsFile());
	std::error_code error;
	const auto modified = std::filesystem::last_write_time(path, error);
	if (found != cache.end() && found->second.modified == modified)
	{
		found->second.checkAfter = now + 1;
		return found->second.preview;
	}

	Remove(id);
	if (cache.size() >= cacheLimit)
	{
		const auto oldest = std::ranges::min_element(cache, {}, [](const auto& pair) { return pair.second.lastUsed; });
		// Never evict a texture referenced by this frame's draw list.
		if (oldest->second.lastUsed == frame) return {};
		Remove(oldest->first);
	}

	--remaining;
	// Cache failures too, until the source changes.
	auto& entry = cache[id];
	entry.lastUsed = frame;
	entry.modified = modified;
	entry.checkAfter = now + 1;
	try
	{
		if (!error) entry.preview = LoadPreview(path);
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
	Graphics::destroy(it->second.preview.handle);
	cache.erase(it);
}

void LibraryThumbnails::Clear()
{
	for (const auto& [id, entry] : cache) Graphics::destroy(entry.preview.handle);
	cache.clear();
}
