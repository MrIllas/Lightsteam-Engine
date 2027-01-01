#include "Globals.h"
#include "LibraryThumbnails.h"
#include "AssetPreview.h"
#include "GameConfig.h"
#include "Material.h"
#include "ModuleResources.h"
#include "ProjectCatalog.h"
#include "ResourceMaterial.h"
#include "ResourceShader.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"
#include "Tools/DevILUtilities.h"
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

	uint64_t ShaderRevision(const std::string& id)
	{
		ResourceShader* resource = ResourceProperties::Instance()->Find<ResourceShader>(id.c_str());
		return resource && resource->GetShader() ? resource->GetShader()->Revision() : 0;
	}

	// DevIL's origin and filter are shared with the engine's texture importer.
	struct PreviewImage
	{
		std::lock_guard<std::mutex> lock{DevILUtilities::imageMutex};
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
		const std::fpos<_Mbstatet> size = file.tellg();
		if (size < 128)
			return {};
		file.seekg(0);
		std::string header(128, 0);
		if (!file.read(header.data(), header.size()))
			return {};
		const std::pair<int, int> widthPair = Radiance::Dimensions(header, size_t(size));
		const int& width = widthPair.first;
		const int& height = widthPair.second;
		const int w = std::min(resolution, width), h = w / 2;
		std::vector<float> row(width * 4);
		std::vector<uint8_t> pixels(w * h * 4);
		for (int y = 0; y < h; ++y)
		{
			int sy = (2 * y + 1) * height / (2 * h);
			file.seekg(128 + std::streamoff(sy) * width * 16);
			if (!file.read(reinterpret_cast<char*>(row.data()), std::streamsize(width) * 16))
				return {};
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
		const std::string bytes = GameFiles::Read(path);
		PreviewImage image;
		if (bytes.empty() || !ilLoadL(IL_TYPE_UNKNOWN, bytes.data(), static_cast<ILuint>(bytes.size())) ||
			!ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE))
			return {};

		int width = ilGetInteger(IL_IMAGE_WIDTH);
		int height = ilGetInteger(IL_IMAGE_HEIGHT);
		int originalWidth = width, originalHeight = height;
		if (width <= 0 || height <= 0)
			return {};
		const int longest = std::max(width, height);
		if (longest > previewSize)
		{
			width = std::max(1, width * previewSize / longest);
			height = std::max(1, height * previewSize / longest);
			iluImageParameter(ILU_FILTER, ILU_BILINEAR);
			if (!iluScale(width, height, 1))
				return {};
		}
		return {Graphics::CreateTexture(width, height, ilGetData()), width, height, false, originalWidth, originalHeight};
	}
}

LibraryThumbnails::LibraryThumbnails() = default;
LibraryThumbnails::~LibraryThumbnails() = default;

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
		const Texture& texture = resource.texture->texture;
		if (texture.w && texture.h && Graphics::IsTexture(texture.id))
		{
			return {texture.id, static_cast<int>(texture.w), static_cast<int>(texture.h), true};
		}
	}

	const std::string id = resource.GetUUID();
	const int resolution = displaySize > 128 ? 256 : 128;
	const double now = ImGui::GetTime();
	std::unordered_map<std::string, LibraryThumbnails::Cached>::iterator found = cache.find(id);
	if (found != cache.end())
	{
		LibraryThumbnails::Cached& entry = found->second;
		if (entry.lastUsed == frame)
			return entry.preview;
		entry.lastUsed = frame;
		if (!remaining || (entry.resolution >= resolution && now < entry.checkAfter))
		{
			return entry.preview;
		}
	}
	if (!remaining)
		return {};

	const std::filesystem::path path = Projects::FromUtf8(resource.GetAssetsFile());
	std::error_code error;
	const std::filesystem::file_time_type modified = std::filesystem::last_write_time(path, error);
	if (found != cache.end() && found->second.resolution >= resolution && found->second.modified == modified)
	{
		found->second.checkAfter = now + 1;
		return found->second.preview;
	}

	// Cache failures too, until the source changes.
	LibraryThumbnails::Cached* reserved = Reserve(id, resolution, Slots(resolution));
	if (!reserved)
		return {};
	LibraryThumbnails::Cached& entry = *reserved;
	entry.modified = modified;
	entry.checkAfter = now + 1;
	try
	{
		if (!error && radiance)
			entry.preview = LoadRadiancePreview(resource.GetProjectFile(), resolution);
		else if (!error)
			entry.preview = LoadPreview(path, resolution);
	}
	catch (const std::exception& exception)
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot preview %s: %s", resource.GetAssetsFile().c_str(), exception.what());
	}
	return entry.preview;
}

LibraryThumbnails::Preview LibraryThumbnails::Get(ResourceMaterial& resource, float displaySize)
{
	const std::string id = resource.GetUUID();
	int resolution = 128;
	if (displaySize > 128)
		resolution = 256;
	else if (displaySize <= 48)
		resolution = 64;
	std::unordered_map<std::string, LibraryThumbnails::Cached>::iterator found = cache.find(id);
	if (found != cache.end())
	{
		LibraryThumbnails::Cached& entry = found->second;
		if (entry.lastUsed == frame)
			return entry.preview;
		entry.lastUsed = frame;
		if (!remaining || !Graphics::Recording())
			return entry.preview;
		if (entry.resolution >= resolution && entry.resources == Resource::Changes() && entry.materialRevision == resource.Revision() &&
			entry.shaderRevision == ShaderRevision(entry.shader))
		{
			return entry.preview;
		}
	}
	if (!remaining || !Graphics::Recording())
		return {};

	// Each color target also owns a depth image.
	const size_t slots = resolution == 64 ? 1 : 2 * Slots(resolution);
	LibraryThumbnails::Cached* entry = Reserve(id, resolution, slots);
	if (!entry)
		return {};
	try
	{
		if (!materialPreview || materialPreview->Revision() != Resource::Changes())
		{
			materialPreview = std::make_unique<AssetPreview>(resource);
		}
		if (std::shared_ptr<Material> surface = resource.Get())
		{
			entry->shader = surface->ShaderId();
			const Graphics::Handle image = materialPreview->Thumbnail(surface, resolution);
			entry->preview = {image, resolution, resolution, true};
		}
	}
	catch (const std::exception& exception)
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot preview %s: %s", resource.GetAssetsFile().c_str(), exception.what());
	}
	entry->resources = Resource::Changes();
	entry->materialRevision = resource.Revision();
	entry->shaderRevision = ShaderRevision(entry->shader);
	return entry->preview;
}

LibraryThumbnails::Cached* LibraryThumbnails::Reserve(const std::string& id, int resolution, size_t slots)
{
	Remove(id);
	while (usedSlots + slots > cacheLimit)
	{
		const std::unordered_map<std::string, LibraryThumbnails::Cached>::iterator oldest =
			std::ranges::min_element(cache, {}, [](const std::pair<const std::string, LibraryThumbnails::Cached>& pair)
		{
			return pair.second.lastUsed;
		});
		// Never evict a texture referenced by this frame's draw list.
		if (oldest->second.lastUsed == frame)
			return nullptr;
		Remove(oldest->first);
	}
	--remaining;
	LibraryThumbnails::Cached& entry = cache[id];
	entry.resolution = resolution;
	entry.slots = slots;
	usedSlots += slots;
	entry.lastUsed = frame;
	return &entry;
}

void LibraryThumbnails::Remove(const std::string& id)
{
	models.Remove(id);
	const std::unordered_map<std::string, Cached>::iterator it = cache.find(id);
	if (it == cache.end())
		return;
	usedSlots -= it->second.slots;
	Graphics::Destroy(it->second.preview.handle);
	cache.erase(it);
}

void LibraryThumbnails::Clear()
{
	scenes.Clear();
	models.Clear();
	materialPreview.reset();
	fonts.Clear();
	for (const std::pair<const std::string, Cached>& item : cache)
	{
		Graphics::Destroy(item.second.preview.handle);
	}
	cache.clear();
	usedSlots = 0;
}
