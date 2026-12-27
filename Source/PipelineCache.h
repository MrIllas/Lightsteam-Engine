#pragma once

#include <filesystem>
#include <string_view>
#include <vulkan/vulkan.h>

namespace Graphics
{
	// Driver-managed pipeline data belongs to one device and outlives its pipelines.
	class PipelineCache
	{
	public:
		void Open(VkDevice device, const VkPhysicalDeviceProperties& properties);
		void Close(VkDevice device, bool save);
		VkPipelineCache Handle() const;
		static bool Compatible(std::string_view bytes, const VkPhysicalDeviceProperties& properties);

	private:
		std::filesystem::path path;
		VkPipelineCache cache = VK_NULL_HANDLE;
	};
}
