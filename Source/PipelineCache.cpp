#include "PipelineCache.h"
#include "GameConfig.h"

#include <SDL3/SDL.h>
#include <cstdio>
#include <cstring>
#include <memory>

namespace
{
	constexpr size_t maxBytes = 64 * 1024 * 1024;

	// Detect damaged or truncated local cache files before handing opaque data to the driver.
	uint32_t Checksum(std::string_view data)
	{
		uint32_t result = 2166136261u;
		for (unsigned char byte : data)
		{
			result ^= byte;
			result *= 16777619u;
		}
		return result;
	}

	std::filesystem::path CachePath(const VkPhysicalDeviceProperties& properties)
	{
		std::unique_ptr<char, decltype(&SDL_free)> root(SDL_GetPrefPath("Lightsteam", "Engine"), SDL_free);
		if (!root)
			return {};
		std::string name = "Vulkan-" + std::to_string(properties.vendorID) + "-" + std::to_string(properties.deviceID) + "-" +
			std::to_string(properties.driverVersion) + ".cache";
		return std::filesystem::path(reinterpret_cast<const char8_t*>(root.get())) / name;
	}
}

bool Graphics::PipelineCache::Compatible(std::string_view bytes, const VkPhysicalDeviceProperties& properties)
{
	VkPipelineCacheHeaderVersionOne header{};
	if (bytes.size() < sizeof(header) || bytes.size() > maxBytes)
		return false;
	std::memcpy(&header, bytes.data(), sizeof(header));
	return header.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE && header.headerSize == sizeof(header) &&
		header.vendorID == properties.vendorID && header.deviceID == properties.deviceID &&
		std::memcmp(header.pipelineCacheUUID, properties.pipelineCacheUUID, VK_UUID_SIZE) == 0;
}

void Graphics::PipelineCache::Open(VkDevice device, const VkPhysicalDeviceProperties& properties)
{
	VkPipelineCacheCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
	std::string bytes;
	try
	{
		path = CachePath(properties);
		std::error_code error;
		const uint64_t size = std::filesystem::file_size(path, error);
		if (!error && size > sizeof(uint32_t) && size <= maxBytes + sizeof(uint32_t))
		{
			bytes = GameFiles::Read(path);
			if (bytes.size() == size)
			{
				uint32_t checksum;
				std::memcpy(&checksum, bytes.data() + bytes.size() - sizeof(checksum), sizeof(checksum));
				bytes.resize(bytes.size() - sizeof(checksum));
				if (Compatible(bytes, properties) && checksum == Checksum(bytes))
				{
					info.initialDataSize = bytes.size();
					info.pInitialData = bytes.data();
				}
			}
		}
	}
	catch (const std::exception& e)
	{
		std::fprintf(stderr, "Reading Vulkan pipeline cache failed. %s\n", e.what());
	}

	if (vkCreatePipelineCache(device, &info, nullptr, &cache) == VK_SUCCESS)
		return;
	info.initialDataSize = 0;
	info.pInitialData = nullptr;
	if (vkCreatePipelineCache(device, &info, nullptr, &cache) != VK_SUCCESS)
		cache = VK_NULL_HANDLE;
}

void Graphics::PipelineCache::Close(VkDevice device, bool save)
{
	if (!cache)
		return;
	try
	{
		size_t size = 0;
		if (save && !path.empty() && vkGetPipelineCacheData(device, cache, &size, nullptr) == VK_SUCCESS &&
			size > sizeof(VkPipelineCacheHeaderVersionOne) && size <= maxBytes)
		{
			std::string data(size, '\0');
			if (vkGetPipelineCacheData(device, cache, &size, data.data()) == VK_SUCCESS)
			{
				data.resize(size);
				const uint32_t checksum = Checksum(data);
				data.append(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
				GameFiles::Replace(path, data);
			}
		}
	}
	catch (const std::exception& e)
	{
		std::fprintf(stderr, "Saving Vulkan pipeline cache failed. %s\n", e.what());
	}
	vkDestroyPipelineCache(device, cache, nullptr);
	cache = VK_NULL_HANDLE;
	path.clear();
}

VkPipelineCache Graphics::PipelineCache::Handle() const
{
	return cache;
}
