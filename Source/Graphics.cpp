#include "Graphics.h"
#include "RenderProfile.h"
#if LIGHTSTEAM_HAS_RAYS
#include "Pipelines/RayTracing/RayLighting.h"
#include "Pipelines/RayTracing/RayLightingSpirv.h"
#endif
#if LIGHTSTEAM_HAS_POLYX
#include "Pipelines/Polyx/GraphicsProbe.h"
#endif
#include "GraphicsLimits.h"
#include "GraphicsDepth.h"
#include "GraphicsTexture.h"
#include "GraphicsPick.h"
#include "PipelineCache.h"
#include "ExposureHistory.h"
#include "AutoExposureSpirv.h"
#include "ShaderManager.h"
#include "Material.h"
#include "Animation.h"
#include "SkinningGPU.h"
#include "SkinningSpirv.h"
#include "LightClustersSpirv.h"
#include "Presentation.h"
#include "RenderTrace.h"
#include <vulkan/vulkan.h>
#include <DirectXPackedVector.h>
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_vulkan.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <array>
#include <map>
#include <memory>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

ExposureHistory::~ExposureHistory()
{
	Reset();
}

void ExposureHistory::Reset()
{
	if (texture)
		Graphics::Destroy(texture);
	texture = 0;
	active = false;
}

namespace Graphics
{
	namespace
	{
		namespace trace = RenderTrace;
		void Check(VkResult result, const char* operation)
		{
			if (result != VK_SUCCESS)
			{
				throw std::runtime_error(std::string(operation) + " failed with VkResult " + std::to_string(result) + " (session " +
					std::to_string(trace::session) + ", attempt " + std::to_string(trace::attempt) + ")");
			}
		}

		std::atomic<int> errors{};
		bool validationActive;
		Frame current;
		uint64_t serial;
		uint64_t completedSerial;
		SDL_ThreadID ownerThread;
		void RequireOwner()
		{
			if (SDL_GetCurrentThreadID() != ownerThread)
			{
				throw std::logic_error("Graphics frame accessed from another thread");
			}
		}
		uint32_t timestampBits;
		uint64_t presented;
		VKAPI_ATTR VkBool32 VKAPI_CALL Report(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT type,
			const VkDebugUtilsMessengerCallbackDataEXT* data, void*)
		{
			// The loader also reports broken overlay layers left behind by other programs.
			const bool validation = type & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
			if (validation && severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
				++errors;
			if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT || validation ||
				(data->pMessage && strstr(data->pMessage, "Validation Layer")))
			{
				fprintf(stderr, "Vulkan session=%llu %s\n", trace::session, data->pMessage);
			}
			return VK_FALSE;
		}

		SDL_Window* window;
		VkInstance instance;
		VkDebugUtilsMessengerEXT messenger;
		VkPhysicalDevice gpu;
		VkPhysicalDeviceProperties properties;
		VkDevice device;
		PipelineCache pipelineCache;
		VkQueue queue;
		uint32_t family;
		bool computeQueue = false;
#if LIGHTSTEAM_HAS_RAYS
		bool rayQueries = false;
		bool rayTextures = false;
		constexpr uint32_t rayTextureCount = 64;
		VkPhysicalDeviceAccelerationStructurePropertiesKHR rayLimits{};
		PFN_vkCreateAccelerationStructureKHR createAcceleration{};
		PFN_vkDestroyAccelerationStructureKHR destroyAcceleration{};
		PFN_vkCmdBuildAccelerationStructuresKHR buildAcceleration{};
		PFN_vkGetAccelerationStructureBuildSizesKHR accelerationSizes{};
		PFN_vkGetAccelerationStructureDeviceAddressKHR accelerationAddress{};

		bool rayVertexWrites = false;

		VkBufferUsageFlags RayInputFlags()
		{
			if (!rayQueries)
				return 0;
			return VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
		}
#else
		constexpr VkBufferUsageFlags RayInputFlags()
		{
			return 0;
		}
#endif
		void DispatchSkins(VkCommandBuffer cmd);
		VmaAllocator allocator;
		VkSampler nearestSampler, linearSampler, nearestClamp, linearClamp, panoramaSampler;
		// 3 x 3 wrap pairs, 8 (min, mag, mip) filter combinations and one anisotropic mode.
		VkSampler materialSamplers[3][3][9]{};
		constexpr size_t samplerBudget = 5 + sizeof(materialSamplers) / sizeof(VkSampler);
		float materialAnisotropy = 1.f;
		uint64_t uiGeneration;
		VkDescriptorPool uiPool{};
		uint32_t uiTextureCount{}, uiTextureLimit{};
		ImGui_ImplVulkanH_Window swap;
		bool playerOutput, maintenance;
		bool HasExtension(const std::vector<VkExtensionProperties>& list, const char* name)
		{
			return std::any_of(list.begin(), list.end(), [&](const VkExtensionProperties& e)
			{
				return !strcmp(e.extensionName, name);
			});
		}
		void BlitGame(Handle target);

		// Images hold sRGB bytes. The second view converts to linear light for shading and blending.
		constexpr VkFormat colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
		constexpr VkFormat shadedFormat = VK_FORMAT_R8G8B8A8_SRGB;
		constexpr VkFormat colorViews[] = {colorFormat, shadedFormat};
		constexpr VkFormat opaqueViews[] = {VK_FORMAT_BC1_RGB_UNORM_BLOCK, VK_FORMAT_BC1_RGB_SRGB_BLOCK};
		constexpr VkFormat alphaViews[] = {VK_FORMAT_BC3_UNORM_BLOCK, VK_FORMAT_BC3_SRGB_BLOCK};
		bool blockCompression = false;
		constexpr VkFormat depthFormat = VK_FORMAT_D32_SFLOAT;
		constexpr VkFormat hdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
		constexpr VkImageUsageFlags sampledUsage =
			VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
		constexpr VkImageUsageFlags targetUsage = sampledUsage | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

		struct ImageLimits
		{
			VkImageFormatProperties sampled{}, target{}, depth{}, hdr{};
			VkExtent2D framebuffer{};
		};
		std::unique_ptr<const ImageLimits> imageLimits;

		bool Fits(VkExtent2D size, VkExtent2D maximum)
		{
			return size.width && size.height && size.width <= maximum.width && size.height <= maximum.height;
		}

		bool Fits(VkExtent2D size, const VkImageFormatProperties& image)
		{
			return Fits(size, VkExtent2D{image.maxExtent.width, image.maxExtent.height}) &&
				uint64_t(size.width) * size.height <= image.maxResourceSize / 4;
		}

		bool ImageSupport(
			VkPhysicalDevice candidate, VkFormat format, VkImageUsageFlags usage, VkImageFormatProperties& limits, VkImageCreateFlags flags = 0)
		{
			VkResult result =
				vkGetPhysicalDeviceImageFormatProperties(candidate, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, flags, &limits);
			if (result == VK_ERROR_FORMAT_NOT_SUPPORTED)
				return false;
			Check(result, "vkGetPhysicalDeviceImageFormatProperties");
			return (limits.sampleCounts & VK_SAMPLE_COUNT_1_BIT) != 0;
		}

		const char* InspectImages(VkPhysicalDevice candidate, const VkPhysicalDeviceLimits& limits, ImageLimits& out)
		{
			if (limits.maxSamplerAllocationCount < samplerBudget + IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE)
				return "insufficient engine and UI sampler capacity";
			VkFormatProperties format{}, shaded{};
			vkGetPhysicalDeviceFormatProperties(candidate, colorFormat, &format);
			vkGetPhysicalDeviceFormatProperties(candidate, shadedFormat, &shaded);
			const VkFormatFeatureFlags flags = VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
				VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | (playerOutput ? VK_FORMAT_FEATURE_BLIT_SRC_BIT : 0);
			if ((format.optimalTilingFeatures & shaded.optimalTilingFeatures & flags) != flags ||
				!ImageSupport(candidate, colorFormat, sampledUsage, out.sampled, VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) ||
				!ImageSupport(candidate, colorFormat, targetUsage, out.target, VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT))
				return "RGBA8 sampling, target or blit support";
			if (!ImageSupport(candidate, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, out.depth))
			{
				return "D32_SFLOAT depth attachment unsupported";
			}
			// Layer compositing and bloom need both hardware filtering and radiance blending.
			VkFormatProperties hdr{};
			vkGetPhysicalDeviceFormatProperties(candidate, hdrFormat, &hdr);
			const VkFormatFeatureFlags required =
				VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT;
			if ((hdr.optimalTilingFeatures & required) == required)
			{
				VkImageFormatProperties image{};
				if (ImageSupport(candidate, hdrFormat, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, image))
					out.hdr = image;
			}
			uint32_t bound = uint32_t(limits.viewportBoundsRange[1]);
			out.framebuffer = {std::min({limits.maxFramebufferWidth, limits.maxViewportDimensions[0], limits.maxImageDimension2D, bound}),
				std::min({limits.maxFramebufferHeight, limits.maxViewportDimensions[1], limits.maxImageDimension2D, bound})};
			return nullptr;
		}

		template<class T, class Query> std::vector<T> Enumerate(const char* operation, Query query)
		{
			for (int attempt = 0; attempt < 4; ++attempt)
			{
				uint32_t count = 0;
				VkResult result = query(&count, nullptr);
				if (result == VK_INCOMPLETE)
					continue;
				Check(result, operation);
				if (!count)
					return {};
				if (count > 65536)
					throw std::runtime_error(std::string(operation) + " count exceeds supported limit");
				std::vector<T> values(count);
				result = query(&count, values.data());
				if (result == VK_INCOMPLETE)
					continue;
				Check(result, operation);
				values.resize(count);
				return values;
			}
			throw std::runtime_error(std::string(operation) + " repeatedly returned VK_INCOMPLETE");
		}

		struct SurfaceChoice
		{
			VkSurfaceCapabilitiesKHR caps{};
			VkSurfaceFormatKHR format{};
			VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
			VkExtent2D extent{};
			uint32_t count{};
		};

		const char* InspectSurface(VkPhysicalDevice candidate, const ImageLimits& limits, VkExtent2D requested, bool sync,
			SurfaceChoice& choice, VkSurfaceKHR surface = swap.Surface)
		{
			VkSurfaceCapabilitiesKHR& caps = choice.caps;
			Check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(candidate, surface, &caps), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
			VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
			if (playerOutput)
				usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
			if ((caps.supportedUsageFlags & usage) != usage)
				return "surface image usage unsupported";
			if (!(caps.supportedCompositeAlpha & (VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR | VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR)))
			{
				return "surface composite alpha unsupported";
			}
			choice.extent = caps.currentExtent;
			if (choice.extent.width == UINT32_MAX)
			{
				choice.extent.width = std::clamp(requested.width, caps.minImageExtent.width, caps.maxImageExtent.width);
				choice.extent.height = std::clamp(requested.height, caps.minImageExtent.height, caps.maxImageExtent.height);
			}
			const bool visible = choice.extent.width && choice.extent.height;
			if (visible && !Fits(choice.extent, limits.framebuffer))
				return "surface exceeds framebuffer or viewport limits";
			if (visible && playerOutput && (!Fits(choice.extent, limits.target) || !Fits(choice.extent, limits.depth)))
			{
				return "surface exceeds game target or depth limits";
			}

			std::vector<VkPresentModeKHR> modes =
				Enumerate<VkPresentModeKHR>("vkGetPhysicalDeviceSurfacePresentModesKHR", [&](uint32_t* count, VkPresentModeKHR* data)
			{
				return vkGetPhysicalDeviceSurfacePresentModesKHR(candidate, surface, count, data);
			});
			auto supports = [&](VkPresentModeKHR mode)
			{
				return std::find(modes.begin(), modes.end(), mode) != modes.end();
			};
			if (!supports(VK_PRESENT_MODE_FIFO_KHR))
				return "surface missing FIFO present mode";
			if (!sync)
			{
				VkPresentModeKHR first = playerOutput ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_MAILBOX_KHR;
				VkPresentModeKHR second = playerOutput ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_IMMEDIATE_KHR;
				if (supports(first))
					choice.mode = first;
				else if (supports(second))
					choice.mode = second;
			}
			const bool spare = choice.mode == VK_PRESENT_MODE_FIFO_KHR || (playerOutput && choice.mode == VK_PRESENT_MODE_MAILBOX_KHR);
			choice.count = std::max(caps.minImageCount, framesInFlight + (spare ? 1u : 0u));
			if (caps.maxImageCount)
				choice.count = std::min(choice.count, caps.maxImageCount);
			if (choice.count < framesInFlight)
				return "surface requires fewer than two images";

			std::vector<VkSurfaceFormatKHR> formats =
				Enumerate<VkSurfaceFormatKHR>("vkGetPhysicalDeviceSurfaceFormatsKHR", [&](uint32_t* count, VkSurfaceFormatKHR* data)
			{
				return vkGetPhysicalDeviceSurfaceFormatsKHR(candidate, surface, count, data);
			});
			if (formats.empty())
				return "empty surface format list";
			for (VkFormat wanted : {VK_FORMAT_B8G8R8A8_UNORM, colorFormat, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB})
			{
				for (VkSurfaceFormatKHR pair : formats)
				{
					if (pair.format != wanted || pair.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
						continue;
					VkFormatProperties info{};
					vkGetPhysicalDeviceFormatProperties(candidate, wanted, &info);
					if (!(info.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT))
						continue;
					if (playerOutput && !(info.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT))
						continue;
					VkImageFormatProperties image{};
					if (!ImageSupport(candidate, wanted, usage, image) || (visible && !Fits(choice.extent, image)))
						continue;
					choice.format = pair;
					return nullptr;
				}
			}
			return playerOutput ? "no compatible surface for player blit" : "no compatible UI surface format";
		}

		void ChooseDevice()
		{
			std::vector<VkPhysicalDevice> devices =
				Enumerate<VkPhysicalDevice>("vkEnumeratePhysicalDevices", [&](uint32_t* count, VkPhysicalDevice* data)
			{
				return vkEnumeratePhysicalDevices(instance, count, data);
			});
			int w = 0, h = 0;
			if (window && !SDL_GetWindowSizeInPixels(window, &w, &h))
				throw std::runtime_error(SDL_GetError());
			std::string rejected;
			int best = -1;
			for (VkPhysicalDevice candidate : devices)
			{
				VkPhysicalDeviceProperties info{};
				vkGetPhysicalDeviceProperties(candidate, &info);
				auto reject = [&](const char* reason)
				{
					rejected += std::string("\n") + info.deviceName + " - " + reason;
					if (trace::enabled || validationActive)
					{
						fprintf(stderr, "RENDER1 reject gpu=\"%s\" player=%d reason=\"%s\"\n", info.deviceName, playerOutput, reason);
					}
				};
				if (info.apiVersion < VK_API_VERSION_1_3)
				{
					reject("Vulkan 1.3 required");
					continue;
				}
				VkPhysicalDeviceVulkan13Features features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
				VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features};
				vkGetPhysicalDeviceFeatures2(candidate, &caps);
				if (!features.dynamicRendering)
				{
					reject("dynamic rendering unavailable");
					continue;
				}
				if (window)
				{
					std::vector<VkExtensionProperties> extensions = Enumerate<VkExtensionProperties>("vkEnumerateDeviceExtensionProperties",
						[&](uint32_t* count, VkExtensionProperties* data)
					{
						return vkEnumerateDeviceExtensionProperties(candidate, nullptr, count, data);
					});
					if (!HasExtension(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
					{
						reject("VK_KHR_swapchain unavailable");
						continue;
					}
				}
				uint32_t n = 0;
				vkGetPhysicalDeviceQueueFamilyProperties(candidate, &n, nullptr);
				std::vector<VkQueueFamilyProperties> families(n);
				vkGetPhysicalDeviceQueueFamilyProperties(candidate, &n, families.data());
				uint32_t i = 0;
				for (; i < n; ++i)
				{
					if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !families[i].queueCount)
						continue;
					if (!window)
						break;
					VkBool32 present = false;
					Check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, swap.Surface, &present), "vkGetPhysicalDeviceSurfaceSupportKHR");
					if (present)
						break;
				}
				if (i == n)
				{
					reject(window ? "no graphics queue with presentation support" : "no graphics queue");
					continue;
				}
				ImageLimits images;
				if (const char* reason = InspectImages(candidate, info.limits, images))
				{
					reject(reason);
					continue;
				}
				if (window)
				{
					SurfaceChoice surface;
					if (const char* reason = InspectSurface(candidate, images, {uint32_t(w), uint32_t(h)}, true, surface))
					{
						reject(reason);
						continue;
					}
				}
				int score = info.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 1;
				if (score <= best)
					continue;
				best = score;
				gpu = candidate;
				properties = info;
				imageLimits = std::make_unique<const ImageLimits>(images);
				family = i;
				computeQueue = (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
				timestampBits = families[i].timestampValidBits;
			}
			if (best < 0)
				throw std::runtime_error("No compatible Vulkan graphics device" + rejected);
		}
	}

	int ValidationErrors()
	{
		return errors.load();
	}
	bool ValidationEnabled()
	{
		return validationActive;
	}
	std::string DeviceName()
	{
		return properties.deviceName;
	}
	std::string ApiVersion()
	{
		uint32_t v = properties.apiVersion;
		return std::to_string(VK_API_VERSION_MAJOR(v)) + "." + std::to_string(VK_API_VERSION_MINOR(v)) + "." +
			std::to_string(VK_API_VERSION_PATCH(v));
	}

	void Initialize(SDL_Window* native, bool validation, bool player, uint64_t initialFrame)
	{
		trace::enabled = SDL_getenv("LIGHTSTEAM_RENDER_TRACE") != nullptr;
		++trace::session;
		trace::generation = trace::attempt = 0;
		trace::counts = {};
		validationActive = false;
		ownerThread = SDL_GetCurrentThreadID();
		current = {};
		playerOutput = native && player;
		presented = initialFrame;
		window = native;
		errors = 0;
		std::vector<const char*> extensions;
		maintenance = false;
		if (window)
		{
			uint32_t count = 0;
			const char* const* names = SDL_Vulkan_GetInstanceExtensions(&count);
			if (!names)
				throw std::runtime_error(SDL_GetError());
			extensions.assign(names, names + count);
			std::vector<VkExtensionProperties> available =
				Enumerate<VkExtensionProperties>("vkEnumerateInstanceExtensionProperties", [](uint32_t* count, VkExtensionProperties* data)
			{
				return vkEnumerateInstanceExtensionProperties(nullptr, count, data);
			});
			maintenance = HasExtension(available, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME) &&
				HasExtension(available, VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
			if (maintenance)
			{
				extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
				extensions.push_back(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
			}
		}
		VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
		app.pApplicationName = "Lightsteam Engine";
		app.apiVersion = VK_API_VERSION_1_3;
		VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
		ci.pApplicationInfo = &app;
		const char* layer = "VK_LAYER_KHRONOS_validation";
		VkDebugUtilsMessengerCreateInfoEXT debug{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
		if (validation)
		{
			debug.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
				VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
			debug.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT |
				VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
			debug.pfnUserCallback = Report;
			ci.pNext = &debug;
			ci.enabledLayerCount = 1;
			ci.ppEnabledLayerNames = &layer;
			extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
		}
		ci.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
		ci.ppEnabledExtensionNames = extensions.data();
		VkInstance createdInstance{};
		VkResult result = vkCreateInstance(&ci, nullptr, &createdInstance);
		if (result == VK_ERROR_LAYER_NOT_PRESENT && validation)
		{
			throw std::runtime_error("Install the Vulkan SDK validation layers or set VK_LAYER_PATH to the SDK Bin directory");
		}
		Check(result, "vkCreateInstance");
		instance = createdInstance;
		if (validation)
		{
			debug.messageSeverity &= ~VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
			PFN_vkCreateDebugUtilsMessengerEXT create =
				reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
			if (!create)
				throw std::runtime_error("Missing debug utils extension");
			VkDebugUtilsMessengerEXT createdMessenger{};
			Check(create(instance, &debug, nullptr, &createdMessenger), "vkCreateDebugUtilsMessengerEXT");
			messenger = createdMessenger;
			validationActive = true;
		}
		if (window)
		{
			VkSurfaceKHR createdSurface{};
			if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &createdSurface))
			{
				throw std::runtime_error(SDL_GetError());
			}
			swap.Surface = createdSurface;
		}
		ChooseDevice();
		float priority = 1;
		VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
		q.queueFamilyIndex = family;
		q.queueCount = 1;
		q.pQueuePriorities = &priority;
		VkPhysicalDeviceVulkan13Features features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
		features.dynamicRendering = true;
		// Every Vulkan 1.3 device has this. HLSL discard needs it.
		features.shaderDemoteToHelperInvocation = true;
		VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features};
		VkPhysicalDeviceFeatures supportedFeatures{}, enabled{};
		vkGetPhysicalDeviceFeatures(gpu, &supportedFeatures);
		blockCompression = supportedFeatures.textureCompressionBC != VK_FALSE;
		enabled.textureCompressionBC = blockCompression;
		enabled.samplerAnisotropy = supportedFeatures.samplerAnisotropy;
		materialAnisotropy = enabled.samplerAnisotropy ? std::min(8.f, properties.limits.maxSamplerAnisotropy) : 1.f;
		dc.pEnabledFeatures = &enabled;
		std::vector<const char*> deviceExtensions;
		if (window)
			deviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
		VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR completion{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR};
		if (maintenance)
		{
			std::vector<VkExtensionProperties> list =
				Enumerate<VkExtensionProperties>("vkEnumerateDeviceExtensionProperties", [](uint32_t* count, VkExtensionProperties* data)
			{
				return vkEnumerateDeviceExtensionProperties(gpu, nullptr, count, data);
			});
			maintenance = HasExtension(list, VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME);
			if (maintenance)
			{
				VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &completion};
				vkGetPhysicalDeviceFeatures2(gpu, &caps);
				maintenance = completion.swapchainMaintenance1;
				if (maintenance)
				{
					features.pNext = &completion;
					deviceExtensions.push_back(VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME);
				}
			}
		}
#if LIGHTSTEAM_HAS_RAYS
		const char* required[] = {
			VK_KHR_RAY_QUERY_EXTENSION_NAME, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME};
		const std::vector<VkExtensionProperties> rayExtensions =
			Enumerate<VkExtensionProperties>("vkEnumerateDeviceExtensionProperties", [](uint32_t* count, VkExtensionProperties* data)
		{
			return vkEnumerateDeviceExtensionProperties(gpu, nullptr, count, data);
		});
		VkPhysicalDeviceRayQueryFeaturesKHR query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
		VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
		VkPhysicalDeviceBufferDeviceAddressFeatures address{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
		VkPhysicalDeviceDescriptorIndexingFeatures indexing{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
		rayQueries = false;
		rayTextures = false;
		if (computeQueue && supportedFeatures.shaderInt64 && !SDL_getenv("LIGHTSTEAM_DISABLE_RAY_QUERIES") &&
			std::ranges::all_of(required, [&](const char* name)
		{
			return HasExtension(rayExtensions, name);
		}))
		{
			query.pNext = &acceleration;
			acceleration.pNext = &address;
			address.pNext = &indexing;
			VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &query};
			vkGetPhysicalDeviceFeatures2(gpu, &caps);
			if (query.rayQuery && acceleration.accelerationStructure && address.bufferDeviceAddress)
			{
				rayLimits = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
				VkPhysicalDeviceProperties2 details{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &rayLimits};
				vkGetPhysicalDeviceProperties2(gpu, &details);
				acceleration = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &address, VK_TRUE};
				address = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES, features.pNext, VK_TRUE};
				const VkPhysicalDeviceLimits& limits = properties.limits;
				if (indexing.shaderSampledImageArrayNonUniformIndexing && limits.maxPerStageDescriptorSampledImages >= rayTextureCount + 3 &&
					limits.maxDescriptorSetSampledImages >= rayTextureCount + 3 && limits.maxPerStageResources >= rayTextureCount + 10)
				{
					indexing = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES, address.pNext};
					indexing.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
					address.pNext = &indexing;
					rayTextures = true;
				}
				features.pNext = &query;
				enabled.shaderInt64 = VK_TRUE;
				enabled.vertexPipelineStoresAndAtomics = supportedFeatures.vertexPipelineStoresAndAtomics;
				rayVertexWrites = enabled.vertexPipelineStoresAndAtomics != VK_FALSE;
				deviceExtensions.insert(deviceExtensions.end(), std::begin(required), std::end(required));
				rayQueries = true;
			}
		}
#endif
		dc.enabledExtensionCount = uint32_t(deviceExtensions.size());
		dc.ppEnabledExtensionNames = deviceExtensions.data();
		dc.queueCreateInfoCount = 1;
		dc.pQueueCreateInfos = &q;
		VkDevice createdDevice{};
		Check(vkCreateDevice(gpu, &dc, nullptr, &createdDevice), "vkCreateDevice");
		device = createdDevice;
		Presentation::Configure(device, family, maintenance);
		vkGetDeviceQueue(device, family, 0, &queue);
		VmaAllocatorCreateInfo ac{};
#if LIGHTSTEAM_HAS_RAYS
		if (rayQueries)
		{
			createAcceleration =
				reinterpret_cast<PFN_vkCreateAccelerationStructureKHR>(vkGetDeviceProcAddr(device, "vkCreateAccelerationStructureKHR"));
			destroyAcceleration =
				reinterpret_cast<PFN_vkDestroyAccelerationStructureKHR>(vkGetDeviceProcAddr(device, "vkDestroyAccelerationStructureKHR"));
			buildAcceleration =
				reinterpret_cast<PFN_vkCmdBuildAccelerationStructuresKHR>(vkGetDeviceProcAddr(device, "vkCmdBuildAccelerationStructuresKHR"));
			accelerationSizes = reinterpret_cast<PFN_vkGetAccelerationStructureBuildSizesKHR>(
				vkGetDeviceProcAddr(device, "vkGetAccelerationStructureBuildSizesKHR"));
			accelerationAddress = reinterpret_cast<PFN_vkGetAccelerationStructureDeviceAddressKHR>(
				vkGetDeviceProcAddr(device, "vkGetAccelerationStructureDeviceAddressKHR"));
			rayQueries = createAcceleration && destroyAcceleration && buildAcceleration && accelerationSizes && accelerationAddress;
			if (rayQueries)
				ac.flags |= VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
		}
#endif
		ac.vulkanApiVersion = app.apiVersion;
		ac.instance = instance;
		ac.physicalDevice = gpu;
		ac.device = device;
		VmaAllocator createdAllocator{};
		Check(vmaCreateAllocator(&ac, &createdAllocator), "vmaCreateAllocator");
		allocator = createdAllocator;
		// The device check reserves two more samplers for ImGui.
		VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
		sampler.maxLod = VK_LOD_CLAMP_NONE;
		sampler.minFilter = sampler.magFilter = VK_FILTER_NEAREST;
		VkSampler createdSampler{};
		Check(vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(nearest)");
		nearestSampler = createdSampler;
		sampler.minFilter = sampler.magFilter = VK_FILTER_LINEAR;
		sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
		Check(vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(linear)");
		linearSampler = createdSampler;
		sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		Check(vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(panorama)");
		panoramaSampler = createdSampler;
		sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		Check(vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(clamp)");
		linearClamp = createdSampler;
		sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
		sampler.minFilter = sampler.magFilter = VK_FILTER_NEAREST;
		Check(vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(nearest clamp)");
		nearestClamp = createdSampler;
		pipelineCache.Open(device, properties);
		if (validation || trace::enabled)
		{
			fprintf(stderr,
				"RENDER1 device session=%llu player=%d layer=%s debug_utils=%d gpu=\"%s\" api=%s "
				"driver=%u family=%u dynamic_rendering=1 timestamp_bits=%u period_ns=%g "
				"max_image=%u max_samplers=%u engine_samplers=5 max_ubo=%u alignment=%llu\n",
				trace::session, player, validationActive ? layer : "off", messenger != nullptr, properties.deviceName, ApiVersion().c_str(),
				properties.driverVersion, family, timestampBits, properties.limits.timestampPeriod, properties.limits.maxImageDimension2D,
				properties.limits.maxSamplerAllocationCount, properties.limits.maxUniformBufferRange,
				(unsigned long long)properties.limits.minUniformBufferOffsetAlignment);
		}
	}

	namespace
	{
		bool dirty = true, vsync = true;
		bool uiReady;
		VkRenderPass panelPass;
		struct Resource
		{
			virtual ~Resource() = default;
		};

		// Each pool moves with the submission that used it. No query waits on the render path.
		std::map<std::string_view, float> gpuTimes;
		bool requestTimings = false;

		struct Timestamps
		{
			static constexpr uint32_t capacity = 128;
			VkQueryPool pool{};
			uint32_t used{};
			unsigned long long attempt{};
			struct Timestamp
			{
				const char* name;
				Handle target;
				uint32_t start = unused;
			} marks[capacity]{};

			void Begin(VkCommandBuffer cmd, bool frame = false)
			{
				measuring = frame && (requestTimings || trace::enabled);
				if (frame)
					requestTimings = false;
				if ((!measuring && !trace::enabled) || !timestampBits)
					return;
				if (!pool)
				{
					VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
					info.queryType = VK_QUERY_TYPE_TIMESTAMP;
					info.queryCount = capacity;
					Check(vkCreateQueryPool(device, &info, nullptr, &pool), "vkCreateQueryPool");
				}
				used = 0;
				vkCmdResetQueryPool(cmd, pool, 0, capacity);
			}

			bool measuring = false;
			uint32_t Mark(VkCommandBuffer cmd, const char* name, Handle target = 0, uint32_t start = unused, bool final = false)
			{
				if ((!trace::enabled && !measuring) || !pool || used >= capacity - (final ? 0u : 1u))
					return unused;
				marks[used] = {name, target, start};
				vkCmdWriteTimestamp(cmd, used ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pool, used);
				return used++;
			}

			void Collect()
			{
				if (!used)
					return;
				uint64_t ticks[capacity]{};
				VkResult result = vkGetQueryPoolResults(device, pool, 0, used, sizeof(ticks), ticks, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
				if (result == VK_SUCCESS)
				{
					const uint64_t mask = UINT64_MAX >> (64 - timestampBits);
					if (measuring)
					{
						gpuTimes.clear();
						for (uint32_t i = 1; i < used; ++i)
						{
							const Timestamp& mark = marks[i];
							if (mark.start < i)
							{
								const uint64_t elapsed = (ticks[i] - ticks[mark.start]) & mask;
								gpuTimes[mark.name] += float(double(elapsed) * properties.limits.timestampPeriod / 1e6);
							}
						}
						const uint64_t frame = (ticks[used - 1] - ticks[0]) & mask;
						gpuTimes["frame"] = float(double(frame) * properties.limits.timestampPeriod / 1e6);
					}
					for (uint32_t i = 1; trace::enabled && i < used; ++i)
					{
						fprintf(stderr, "RENDER1 gpu session=%llu attempt=%llu op=%s target=%u elapsed_ns=%.0f\n", trace::session, attempt,
							marks[i].name, marks[i].target, double((ticks[i] - ticks[i - 1]) & mask) * properties.limits.timestampPeriod);
					}
				}
				else
				{
					fprintf(stderr, "RENDER1 vkGetQueryPoolResults result=%d attempt=%llu\n", result, attempt);
				}
				used = 0;
			}

			void Release()
			{
				if (pool)
					vkDestroyQueryPool(device, pool, nullptr);
				pool = nullptr;
				used = 0;
			}
		};
		Timestamps transferTimes;
		struct Flight
		{
			Presentation::Frame frame{};
			VkSemaphore acquire{};
			VkFence pending{};
			uint64_t submitted = 0;
			bool mainWindow{};
			bool awaitingTail{};
			VkCommandBuffer transfers{};
			std::vector<std::unique_ptr<Resource>> retired;
			Timestamps graphicsTimes, uploadTimes;
		};
		std::array<Flight, framesInFlight> flights;
		uint32_t slot, nextSlot;
		VkCommandBuffer commands;
		VkCommandPool uploadPool;
		VkCommandBuffer uploads;
		std::vector<std::unique_ptr<Resource>> retiring;
		void ResetDraws();
		void ReleaseUnusedInputs();
		void FlushDraws();
		VkPipeline boundPipeline;
		VkBuffer boundMesh;
		MaterialBinding boundMaterial;

		void MemorySnapshot(const char* event)
		{
			if (!trace::enabled || !allocator)
				return;
			VmaTotalStatistics stats{};
			vmaCalculateStatistics(allocator, &stats);
			VmaStatistics& total = stats.total.statistics;
			fprintf(stderr,
				"RENDER1 memory session=%llu attempt=%llu event=%s allocations=%u bytes=%llu blocks=%llu "
				"pending=%zu retired0=%zu retired1=%zu\n",
				trace::session, trace::attempt, event, total.allocationCount, (unsigned long long)total.allocationBytes,
				(unsigned long long)total.blockBytes, retiring.size(), flights[0].retired.size(), flights[1].retired.size());
		}

		// A frame fence covers draw data, staging buffers and resources last used in
		// this submission, including any secondary viewports submitted on the queue.
		void WaitFor(Flight& flight)
		{
			if (flight.awaitingTail)
				throw std::logic_error("Incomplete detached submission requires shutdown");
			if (!flight.pending)
				return;
			{
				trace::Timer timer{trace::counts.waitNs};
				Check(vkWaitForFences(device, 1, &flight.pending, VK_TRUE, UINT64_MAX), "vkWaitForFences");
			}
			flight.pending = nullptr;
			completedSerial = std::max(completedSerial, flight.submitted);
			flight.graphicsTimes.Collect();
			flight.uploadTimes.Collect();
			if (flight.transfers)
			{
				vkFreeCommandBuffers(device, uploadPool, 1, &flight.transfers);
				flight.transfers = nullptr;
			}
			flight.retired.clear();
		}

		bool Drawable(int& w, int& h)
		{
			return SDL_GetWindowSizeInPixels(window, &w, &h) && w > 0 && h > 0 && !(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED);
		}

		bool DetachedWindowVisible()
		{
			if (!uiReady || playerOutput || !ImGui::GetCurrentContext() || !(ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable))
				return false;
			for (const ImGuiViewport* viewport : ImGui::GetPlatformIO().Viewports)
			{
				if (viewport != ImGui::GetMainViewport() && viewport->PlatformWindowCreated &&
					!(viewport->Flags & ImGuiViewportFlags_IsMinimized))
					return true;
			}
			return false;
		}

		void DrainSkippedWork();

		void BuildSurface(Presentation::Window& w, const SurfaceChoice& choice, bool secondary)
		{
			const VkSurfaceCapabilitiesKHR& caps = choice.caps;
			VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
			ci.surface = w.Surface;
			ci.minImageCount = choice.count;
			ci.imageFormat = choice.format.format;
			ci.imageColorSpace = choice.format.colorSpace;
			ci.imageExtent = choice.extent;
			ci.imageArrayLayers = 1;
			ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
			if (playerOutput)
				ci.imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
			ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
																								 : caps.currentTransform;
			ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
																								   : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
			ci.presentMode = choice.mode;
			ci.clipped = VK_TRUE;
			Presentation::Replace(w, ci, secondary);
			w.SurfaceFormat = choice.format;
			w.PresentMode = choice.mode;
		}

		bool Rebuild()
		{
			SurfaceChoice choice;
			if (window)
			{
				int w, h;
				if (!Drawable(w, h))
					return false;
				if (const char* reason = InspectSurface(gpu, *imageLimits, {uint32_t(w), uint32_t(h)}, vsync, choice))
				{
					throw std::runtime_error(reason);
				}
				if (!choice.extent.width || !choice.extent.height)
					return false;
				if (uiReady && swap.SurfaceFormat.format != choice.format.format)
				{
					throw std::runtime_error("Surface format changed. Restart to recreate the UI pipeline.");
				}
			}
			FinishFrames();
			for (Graphics::Flight& f : flights)
			{
				if (!f.frame.CommandPool)
					Presentation::CreateSlot(f.frame, f.acquire);
			}
			if (!window)
			{
				dirty = false;
				return true;
			}
			BuildSurface(swap, choice, false);
			++trace::generation;
			if (trace::enabled)
			{
				fprintf(stderr, "RENDER1 swap session=%llu generation=%llu extent=%dx%d format=%d mode=%d images=%u\n", trace::session,
					trace::generation, swap.Width, swap.Height, swap.SurfaceFormat.format, swap.PresentMode, swap.ImageCount);
			}
			dirty = false;
			return true;
		}
	}

	void FinishFrames()
	{
		for (Graphics::Flight& flight : flights)
		{
			WaitFor(flight);
		}
	}
	void Resize()
	{
		dirty = true;
	}
	void SetVsync(bool on)
	{
		if (on != vsync)
		{
			vsync = on;
			Resize();
		}
	}
	uint64_t FrameCount()
	{
		return presented;
	}
	uint32_t FrameSlot()
	{
		return slot;
	}

	bool Recording()
	{
		return current.Recording() && commands != nullptr;
	}

	bool Inspecting()
	{
		return current.inspection;
	}

	bool BetweenFrames()
	{
		return current.status == FrameStatus::Idle;
	}

	GpuTimer::GpuTimer(const char* name) : name(name)
	{
		if (Recording())
			start = flights[slot].graphicsTimes.Mark(commands, name);
	}

	GpuTimer::~GpuTimer()
	{
		if (start != unused && Recording())
			flights[slot].graphicsTimes.Mark(commands, name, 0, start);
	}

	float GpuMilliseconds(const char* name)
	{
		requestTimings = true;
		std::map<std::string_view, float>::iterator it = gpuTimes.find(name);
		return it == gpuTimes.end() ? 0.f : it->second;
	}

	Frame BeginFrame(bool inspection)
	{
		RequireOwner();
		if (!BetweenFrames())
		{
			throw std::logic_error("Previous frame not completed");
		}
		// Exceptions after acquire or reset leave the session terminal until shutdown.
		current = {FrameStatus::Fatal, framesInFlight, ++serial};
		++trace::attempt;
		auto skip = [](const char* reason)
		{
			if (trace::enabled)
			{
				fprintf(stderr, "RENDER1 skip session=%llu attempt=%llu reason=%s next_slot=%u\n", trace::session, trace::attempt, reason,
					nextSlot);
			}
			current.status = FrameStatus::Skipped;
			return current;
		};
		int w, h;
		const bool suspended = (window && !Drawable(w, h)) || (dirty && !Rebuild());
		if (suspended && !DetachedWindowVisible())
		{
			return skip("drawable");
		}
		// Command pools and acquire semaphores rotate by CPU slot. Only the
		// framebuffer and the presentation semaphore follow the acquired image.
		WaitFor(flights[nextSlot]);
		// Independent editor windows still need uploads, draw calls and a tail fence while the main window is minimized.
		flights[nextSlot].mainWindow = window && !suspended;
		if (flights[nextSlot].mainWindow)
		{
			const VkSemaphore acquire = flights[nextSlot].acquire;
			trace::Timer timer{trace::counts.acquireNs};
			const VkResult result = Presentation::Acquire(swap, acquire);
			if (result == VK_TIMEOUT || result == VK_NOT_READY)
				return skip("timeout");
			if (result == VK_ERROR_OUT_OF_DATE_KHR)
			{
				Resize();
				return skip("out_of_date");
			}
			if (result == VK_SUBOPTIMAL_KHR)
				Resize();
			else
				Check(result, "vkAcquireNextImageKHR");
		}
		slot = nextSlot;
		boundPipeline = nullptr;
		boundMesh = nullptr;
		boundMaterial = {};
		ReleaseUnusedInputs();
		ResetDraws();
		ImGui_ImplVulkanH_Frame& frame = flights[slot].frame;
		Check(vkResetCommandPool(device, frame.CommandPool, 0), "vkResetCommandPool");
		commands = frame.CommandBuffer;
		VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
		begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		Check(vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer");
		Graphics::Timestamps& times = flights[slot].graphicsTimes;
		times.Begin(commands, true);
		times.Mark(commands, "start");
		current = {FrameStatus::Ready, slot, serial, inspection};
		return current;
	}

	void Present(Frame token, ImDrawData* data, Handle gameTarget)
	{
		RequireOwner();
		if (token.serial != current.serial || token.status != current.status || token.slot != current.slot ||
			(!Recording() && token.status != FrameStatus::Skipped))
		{
			throw std::logic_error("Invalid or expired frame token");
		}
		current.status = FrameStatus::Fatal;
		const bool platforms = window && data && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable);
		if (token.status == FrameStatus::Skipped)
		{
			if (platforms)
				ImGui::UpdatePlatformWindows();
			DrainSkippedWork();
			if (trace::enabled)
			{
				const RenderTrace::Counters& c = trace::counts;
				fprintf(stderr,
					"RENDER1 skipped session=%llu attempt=%llu streams=%u draws=%u uploads=%u "
					"upload_bytes=%llu wait_ns=%llu acquire_ns=%llu\n",
					trace::session, trace::attempt, c.streamWrites, c.draws, c.uploads, c.uploadBytes, c.waitNs, c.acquireNs);
				trace::counts = {};
			}
			current = {};
			return;
		}

		Graphics::Flight& flight = flights[slot];
		ImGui_ImplVulkanH_Frame& frame = flights[slot].frame;
		const bool blit = playerOutput && !data;
		if (blit)
		{
			BlitGame(gameTarget);
		}
		else if (flight.mainWindow)
		{
			VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
			pass.renderPass = swap.RenderPass;
			pass.framebuffer = swap.Frames[swap.FrameIndex].Framebuffer;
			pass.renderArea.extent = {uint32_t(swap.Width), uint32_t(swap.Height)};
			pass.clearValueCount = 1;
			pass.pClearValues = &swap.ClearValue;
			vkCmdBeginRenderPass(commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
			if (data)
				ImGui_ImplVulkan_RenderDrawData(data, commands);
			vkCmdEndRenderPass(commands);
		}
		flight.graphicsTimes.Mark(commands, blit ? "blit" : "ui", 0, unused, true);
		Check(vkEndCommandBuffer(commands), "vkEndCommandBuffer");
		FlushDraws();

		if (platforms)
			ImGui::UpdatePlatformWindows();
		const bool detached = platforms && ImGui::GetPlatformIO().Viewports.Size > 1;
		VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
		VkPipelineStageFlags stage = blit ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		if (flight.mainWindow)
		{
			submit.pWaitDstStageMask = &stage;
			submit.waitSemaphoreCount = submit.signalSemaphoreCount = 1;
			submit.pWaitSemaphores = &flights[slot].acquire;
			submit.pSignalSemaphores = &swap.FrameSemaphores[swap.FrameIndex].RenderCompleteSemaphore;
		}
		// Upload barriers in the first command buffer make new assets visible to
		// this frame. Keep the staging allocations alive until the same fence.
		VkCommandBuffer buffers[]{uploads, commands};
		if (uploads)
		{
			DispatchSkins(uploads);
			transferTimes.Mark(uploads, "uploads");
			Check(vkEndCommandBuffer(uploads), "vkEndCommandBuffer");
		}
		submit.commandBufferCount = uploads ? 2 : 1;
		submit.pCommandBuffers = uploads ? buffers : &buffers[1];
		Check(vkResetFences(device, 1, &frame.Fence), "vkResetFences");
		{
			trace::Timer timer{trace::counts.submitNs};
			Check(vkQueueSubmit(queue, 1, &submit, detached ? VK_NULL_HANDLE : frame.Fence), "vkQueueSubmit");
		}
		flight.awaitingTail = detached;
		flight.submitted = current.serial;
		if (!detached)
			flight.pending = frame.Fence;
		flight.retired.swap(retiring);
		if (trace::enabled)
		{
			if (uploads)
				std::swap(transferTimes, flight.uploadTimes);
			flight.graphicsTimes.attempt = flight.uploadTimes.attempt = trace::attempt;
		}
		flight.transfers = uploads;
		uploads = commands = nullptr;

		VkResult presentResult = VK_SUCCESS;
		if (flight.mainWindow)
		{
			VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
			info.waitSemaphoreCount = info.swapchainCount = 1;
			info.pWaitSemaphores = submit.pSignalSemaphores;
			info.pSwapchains = &swap.Swapchain;
			info.pImageIndices = &swap.FrameIndex;
			trace::Timer timer{trace::counts.presentNs};
			presentResult = Presentation::Present(swap, queue, info);
			if (presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_SUBOPTIMAL_KHR)
				Resize();
			else
				Check(presentResult, "vkQueuePresentKHR");
		}
		if (!current.inspection && presentResult != VK_ERROR_OUT_OF_DATE_KHR)
			++presented;
		if (detached)
		{
			ImGui::RenderPlatformWindowsDefault();
			// Fence the tail of the same queue, including the detached windows.
			Check(vkQueueSubmit(queue, 0, nullptr, frame.Fence), "vkQueueSubmit(tail)");
			flight.pending = frame.Fence;
			flight.awaitingTail = false;
		}
		nextSlot = (slot + 1) % framesInFlight;
		current = {};
		if (trace::enabled)
		{
			RenderTrace::Counters& c = trace::counts;
			fprintf(stderr,
				"RENDER1 submitted session=%llu attempt=%llu generation=%llu slot=%u image=%u "
				"offscreen=%d detached=%d present_result=%d counted=%llu retained=%zu targets=%u draws=%u triangles=%u "
				"mesh_binds=%u pipeline_binds=%u variants=%u probes=%u hits=%u sets=%u uniform_bytes=%llu "
				"uploads=%u upload_bytes=%llu streams=%u stream_bytes=%llu candidates=%u visible=%u "
				"wait_ns=%llu acquire_ns=%llu submit_ns=%llu present_ns=%llu descriptors_ns=%llu pipeline_ns=%llu\n",
				trace::session, trace::attempt, trace::generation, slot, swap.FrameIndex, !window, detached, presentResult,
				(unsigned long long)presented, flight.retired.size(), c.targets, c.draws, c.triangles, c.meshBinds, c.pipelineBinds, c.variants,
				c.probes, c.hits, c.sets, c.uniformBytes, c.uploads, c.uploadBytes, c.streamWrites, c.streamBytes, c.candidates, c.visible,
				c.waitNs, c.acquireNs, c.submitNs, c.presentNs, c.descriptorsNs, c.pipelineNs);
			c = {};
			if (trace::attempt == 1 || trace::attempt % 60 == 0)
				MemorySnapshot("submit");
		}
	}

	namespace
	{
		std::unordered_map<Handle, std::unique_ptr<Resource>> resources;
		Handle nextHandle = 1;

		template<class T> T* Find(Handle h)
		{
			std::unordered_map<unsigned int, std::unique_ptr<Graphics::Resource>>::iterator it = resources.find(h);
			return it != resources.end() ? dynamic_cast<T*>(it->second.get()) : nullptr;
		}

		Handle Store(std::unique_ptr<Resource> resource)
		{
			unsigned int h = nextHandle++;
			resources.emplace(h, std::move(resource));
			return h;
		}

		struct Buffer : Resource
		{
			enum class Access
			{
				Device,
				Write,
				Read
			};
			VkBuffer buffer{};
			VmaAllocation memory{};
			void* mapped{};
			Buffer() = default;
			Buffer(const Buffer&) = delete;
			~Buffer()
			{
				if (buffer)
					vmaDestroyBuffer(allocator, buffer, memory);
			}

			void Create(VkDeviceSize bytes, VkBufferUsageFlags usage, Access access)
			{
				const bool host = access != Access::Device;
				VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
				info.size = bytes;
				info.usage = usage;
				VmaAllocationCreateInfo alloc{};
				alloc.usage = host ? VMA_MEMORY_USAGE_AUTO : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
				if (host)
					alloc.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
						(access == Access::Read ? VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT
												: VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
				VmaAllocationInfo result{};
				Check(vmaCreateBuffer(allocator, &info, &alloc, &buffer, &memory, &result), "vmaCreateBuffer");
				mapped = result.pMappedData;
				if (host && !mapped)
					throw std::runtime_error("VMA did not map the requested host buffer");
				if (trace::enabled && access == Access::Read)
				{
					VkMemoryPropertyFlags flags;
					vmaGetAllocationMemoryProperties(allocator, memory, &flags);
					fprintf(stderr, "RENDER1 readback session=%llu attempt=%llu bytes=%llu coherent=%d cached=%d\n", trace::session,
						trace::attempt, (unsigned long long)bytes, !!(flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT),
						!!(flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT));
				}
			}
			void Write(const void* src, size_t bytes, size_t offset = 0)
			{
				memcpy(static_cast<char*>(mapped) + offset, src, bytes);
				Check(vmaFlushAllocation(allocator, memory, offset, bytes), "vmaFlushAllocation");
			}
		};

		// Lazily build a single transfer list for all assets uploaded before present.
		template<class Record> void Upload(Record&& record)
		{
			if (!uploadPool)
			{
				VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
				pool.queueFamilyIndex = family;
				pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
				Check(vkCreateCommandPool(device, &pool, nullptr, &uploadPool), "vkCreateCommandPool");
			}
			if (!uploads)
			{
				VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
				alloc.commandPool = uploadPool;
				alloc.commandBufferCount = 1;
				Check(vkAllocateCommandBuffers(device, &alloc, &uploads), "vkAllocateCommandBuffers");
				VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
				begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
				Check(vkBeginCommandBuffer(uploads, &begin), "vkBeginCommandBuffer");
				transferTimes.Begin(uploads);
				transferTimes.Mark(uploads, "start");
			}
			record(uploads);
		}

		// A synchronous transfer has its own completion and never resets a frame fence.
		void FlushTransfers(const char* operation)
		{
			trace::Scope timing{operation};
			DispatchSkins(uploads);
			transferTimes.Mark(uploads, operation);
			transferTimes.attempt = trace::attempt;
			const Frame previous = current;
			current.status = FrameStatus::Fatal;
			Check(vkEndCommandBuffer(uploads), "vkEndCommandBuffer");
			VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
			submit.commandBufferCount = 1;
			submit.pCommandBuffers = &uploads;
			VkFenceCreateInfo ci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
			VkFence done;
			Check(vkCreateFence(device, &ci, nullptr, &done), "vkCreateFence");
			VkResult result = vkQueueSubmit(queue, 1, &submit, done);
			if (result != VK_SUCCESS)
			{
				vkDestroyFence(device, done, nullptr);
				Check(result, "vkQueueSubmit(transfer)");
			}
			result = vkWaitForFences(device, 1, &done, VK_TRUE, UINT64_MAX);
			if (result != VK_SUCCESS)
				vkDeviceWaitIdle(device);
			vkDestroyFence(device, done, nullptr);
			Check(result, "vkWaitForFences(transfer)");
			transferTimes.Collect();
			vkFreeCommandBuffers(device, uploadPool, 1, &uploads);
			uploads = nullptr;
			current = previous;
		}

		void DrainSkippedWork()
		{
			if (!uploads && retiring.empty())
				return;
			// Outside the steady frame path, cap accumulation at one skipped update.
			// There are no frame commands referencing these resources on a skip.
			if (uploads)
				FlushTransfers("suspended_uploads");
			FinishFrames();
			retiring.clear();
			if (trace::enabled)
				MemorySnapshot("suspended");
		}

		void RequireReadback()
		{
			RequireOwner();
			if (!BetweenFrames())
			{
				throw std::logic_error("Readback requires completed frame recording");
			}
			FinishFrames();
		}

		void CopyToHost(VkCommandBuffer cmd, VkImage image, const VkBufferImageCopy& region, Buffer& result)
		{
			vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, result.buffer, 1, &region);
			VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
			barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.buffer = result.buffer;
			// Each readback owns its entire buffer.
			barrier.size = VK_WHOLE_SIZE;
			vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &barrier, 0, nullptr);
		}

		void FinishReadback(Buffer& result, void* destination, size_t bytes)
		{
			FlushTransfers("readback_and_pending_uploads");
			Check(vmaInvalidateAllocation(allocator, result.memory, 0, bytes), "vmaInvalidateAllocation");
			memcpy(destination, result.mapped, bytes);
		}

		struct Mesh : Resource
		{
			Buffer data;
			std::unique_ptr<Resource> acceleration;
			VkDescriptorPool skinPool{};
			VkDescriptorSet skinSet{};
			~Mesh() override
			{
				if (skinPool)
					vkDestroyDescriptorPool(device, skinPool, nullptr);
			}
			uint32_t streamSlot = framesInFlight;
			VkDeviceSize capacity{};
			VkDeviceSize indexOffset{};
			uint32_t vertices{}, indices{};
		};

		struct StoragePipeline : Resource
		{
			VkDescriptorSetLayout set{};
			VkPipelineLayout layout{};
			VkPipeline pipeline{};

			~StoragePipeline()
			{
				if (pipeline)
					vkDestroyPipeline(device, pipeline, nullptr);
				if (layout)
					vkDestroyPipelineLayout(device, layout, nullptr);
				if (set)
					vkDestroyDescriptorSetLayout(device, set, nullptr);
			}

			void Create(const uint32_t* code, size_t bytes, const char* entry, VkDescriptorType type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
				bool sampledInput = false, std::span<const VkDescriptorSetLayoutBinding> custom = {})
			{
				VkDescriptorSetLayoutBinding bindings[] = {
					{0, type, 1, VK_SHADER_STAGE_COMPUTE_BIT}, {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT}};
				VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
				info.bindingCount = custom.empty() ? (sampledInput ? 2 : 1) : uint32_t(custom.size());
				info.pBindings = custom.empty() ? bindings : custom.data();
				Check(vkCreateDescriptorSetLayout(device, &info, nullptr, &set), "Compute descriptor layout");
				VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, 16};
				VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
				pl.setLayoutCount = 1;
				pl.pSetLayouts = &set;
				pl.pushConstantRangeCount = 1;
				pl.pPushConstantRanges = &range;
				Check(vkCreatePipelineLayout(device, &pl, nullptr, &layout), "Compute pipeline layout");
				VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
				module.codeSize = bytes;
				module.pCode = code;
				VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
				ci.layout = layout;
				ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
				ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
				ci.stage.pName = entry;
				Check(vkCreateShaderModule(device, &module, nullptr, &ci.stage.module), "Compute shader");
				VkResult status = vkCreateComputePipelines(device, pipelineCache.Handle(), 1, &ci, nullptr, &pipeline);
				vkDestroyShaderModule(device, ci.stage.module, nullptr);
				Check(status, "Compute pipeline");
			}

			void Bind(Mesh& mesh, size_t bytes)
			{
				VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
				VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
				pool.maxSets = 1;
				pool.poolSizeCount = 1;
				pool.pPoolSizes = &size;
				Check(vkCreateDescriptorPool(device, &pool, nullptr, &mesh.skinPool), "Skin pool");
				VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
				alloc.descriptorPool = mesh.skinPool;
				alloc.descriptorSetCount = 1;
				alloc.pSetLayouts = &set;
				Check(vkAllocateDescriptorSets(device, &alloc, &mesh.skinSet), "Skin descriptors");
				VkDescriptorBufferInfo buffer{mesh.data.buffer, 0, bytes};
				VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
				write.dstSet = mesh.skinSet;
				write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
				write.descriptorCount = 1;
				write.pBufferInfo = &buffer;
				vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
			}
		};
		std::unique_ptr<StoragePipeline> skinPipeline, clusterPipeline, meteringPipeline;
		struct SkinJob
		{
			VkDescriptorSet set;
			uint32_t groups;
			uint32_t constants[4];
		};
		std::vector<SkinJob> skinJobs;

		void DispatchSkins(VkCommandBuffer cmd)
		{
			if (skinJobs.empty())
				return;
			// Each job writes a separate stream. Synchronize once for the whole list.
			VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
			ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			ready.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
			vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
				0, 1, &ready, 0, nullptr, 0, nullptr);
			VkPipelineLayout layout = skinPipeline->layout;
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, skinPipeline->pipeline);
			for (Graphics::SkinJob& job : skinJobs)
			{
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &job.set, 0, nullptr);
				vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof job.constants, job.constants);
				vkCmdDispatch(cmd, job.groups, 1, 1);
			}
			VkMemoryBarrier done{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
			done.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
			done.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
			vkCmdPipelineBarrier(
				cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &done, 0, nullptr, 0, nullptr);
			skinJobs.clear();
		}
	}

	bool ComputeSkin(Handle& handle, const std::vector<VertexData>& vertices, const std::vector<uint32_t>& indices,
		const std::vector<Animation::Influence>& influences, const std::vector<JointData>& joints, bool updateSource, bool updateVertices)
	{
		static_assert(sizeof(VertexData) == 72 && sizeof(Animation::Influence) == 64 && sizeof(JointData) == 96);
		RequireOwner();
		if (!computeQueue || !Recording() || vertices.empty() || joints.empty() || vertices.size() != influences.size())
			return false;
		size_t vertexBytes = vertices.size() * sizeof(VertexData);
		size_t weights = vertexBytes + indices.size() * sizeof(uint32_t);
		size_t palette = weights + influences.size() * sizeof(Animation::Influence);
		size_t source = palette + joints.size() * sizeof(JointData);
		size_t bytes = source + vertexBytes;
		size_t groups = (vertices.size() + 63) / 64;
		if (bytes > properties.limits.maxStorageBufferRange || groups > properties.limits.maxComputeWorkGroupCount[0])
			return false;
		if (!skinPipeline)
		{
			std::unique_ptr<Graphics::StoragePipeline> pipeline = std::make_unique<StoragePipeline>();
			pipeline->Create(skinningSpirv, sizeof(skinningSpirv), "Skin");
			skinPipeline = std::move(pipeline);
		}
		Graphics::Mesh* mesh = Find<Mesh>(handle);
		if (!mesh || !mesh->skinSet || mesh->capacity != bytes)
		{
			std::unique_ptr<Graphics::Mesh> fresh = std::make_unique<Mesh>();
			fresh->capacity = bytes;
			fresh->streamSlot = current.slot;
			fresh->data.Create(bytes,
				RayInputFlags() | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
					VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
				Buffer::Access::Device);
			skinPipeline->Bind(*fresh, bytes);
			updateSource = true;
			Destroy(handle);
			mesh = fresh.get();
			handle = Store(std::move(fresh));
		}
		if (mesh->streamSlot != current.slot)
			throw std::logic_error("Wrong flight for skinning");
		mesh->vertices = uint32_t(vertices.size());
		mesh->indices = uint32_t(indices.size());
		mesh->indexOffset = vertexBytes;
		// Keep the bind pose and output on the device. Only the palette normally changes.
		size_t jointBytes = source - palette;
		std::unique_ptr<Buffer> staging;
		const size_t start = updateSource ? vertexBytes : palette;
		const size_t transferred = updateSource || updateVertices ? bytes - start : jointBytes;
		if (trace::enabled)
		{
			++trace::counts.uploads;
			trace::counts.uploadBytes += transferred;
		}
		if (updateSource || updateVertices)
		{
			staging = std::make_unique<Buffer>();
			staging->Create(bytes - start, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Buffer::Access::Write);
			if (updateSource)
			{
				if (!indices.empty())
					staging->Write(indices.data(), weights - vertexBytes);
				staging->Write(influences.data(), palette - weights, weights - start);
			}
			staging->Write(joints.data(), jointBytes, palette - start);
			staging->Write(vertices.data(), vertexBytes, source - start);
		}
		// The upload list is submitted before all camera passes on this flight.
		Upload([&](VkCommandBuffer cmd)
		{
			if (staging)
			{
				VkBufferCopy copy{0, start, bytes - start};
				vkCmdCopyBuffer(cmd, staging->buffer, mesh->data.buffer, 1, &copy);
				retiring.push_back(std::move(staging));
			}
			else
			{
				for (size_t offset = 0; offset < jointBytes; offset += 65536)
				{
					const unsigned char* data = reinterpret_cast<const uint8_t*>(joints.data()) + offset;
					vkCmdUpdateBuffer(cmd, mesh->data.buffer, palette + offset, std::min<size_t>(jointBytes - offset, 65536), data);
				}
			}
			skinJobs.push_back(
				{mesh->skinSet, uint32_t(groups), {mesh->vertices, uint32_t(weights), uint32_t(palette), uint32_t(joints.size() - 1)}});
		});
		return true;
	}

	void ValidateProgramLimits(uint32_t uniformBytes, uint32_t textures, bool instanced)
	{
		const VkPhysicalDeviceLimits& limits = properties.limits;
		const size_t objectBytes = instanced ? maxInstances * sizeof(InstanceData) : sizeof(ObjectData);
		if (limits.maxPerStageDescriptorStorageBuffers < 3 || limits.maxDescriptorSetStorageBuffers < 3)
			throw std::runtime_error("Lighting and bake coordinates require three storage buffer bindings");
		if (std::max({size_t(uniformBytes), objectBytes, sizeof(ViewData)}) > limits.maxUniformBufferRange)
			throw std::runtime_error("Shader uniform block exceeds the device limit");
		const uint32_t images = textures + 9; // Shadow, sky, local probes, scene inputs, AO, depth hierarchy and lightmap.
		const uint32_t samplers = textures + 2;
		if (textures > maxTextures || images > limits.maxPerStageDescriptorSampledImages || samplers > limits.maxPerStageDescriptorSamplers ||
			images > limits.maxDescriptorSetSampledImages || samplers > limits.maxDescriptorSetSamplers)
			throw std::runtime_error("Shader textures and view samplers exceed the device limit");
	}

	constexpr VkImageUsageFlags generatorUsage =
		VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

	void ValidateTextureGenerator(uint32_t width, uint32_t height)
	{
		const VkPhysicalDeviceLimits& limits = properties.limits;
		VkImageFormatProperties supported{};
		if (!computeQueue || !limits.maxPerStageDescriptorStorageImages || !limits.maxDescriptorSetStorageImages ||
			limits.maxComputeWorkGroupInvocations < 64 || limits.maxComputeWorkGroupSize[0] < 8 || limits.maxComputeWorkGroupSize[1] < 8 ||
			!ImageSupport(gpu, colorFormat, generatorUsage, supported) || !Fits({width, height}, supported) || !width || !height ||
			(width - 1) / 8 >= limits.maxComputeWorkGroupCount[0] || (height - 1) / 8 >= limits.maxComputeWorkGroupCount[1])
			throw std::runtime_error("Render Texture generators require an 8x8 compute workgroup and RGBA8 storage at the requested size.");
	}

	uint64_t AvailableDeviceBytes()
	{
		if (!allocator || !gpu)
			return 0;
		VkPhysicalDeviceMemoryProperties heaps{};
		vkGetPhysicalDeviceMemoryProperties(gpu, &heaps);
		VmaBudget budgets[VK_MAX_MEMORY_HEAPS]{};
		vmaGetHeapBudgets(allocator, budgets);
		uint64_t available = 0;
		for (uint32_t i = 0; i < heaps.memoryHeapCount; ++i)
		{
			if (!(heaps.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT))
				continue;
			const VmaBudget& heap = budgets[i];
			if (heap.usage < heap.budget)
				available = std::max<uint64_t>(available, heap.budget - heap.usage);
		}
		return available;
	}

	Handle CreateLightmapCoordinates(std::span<const float> coordinates)
	{
		RequireOwner();
		if (coordinates.empty() || coordinates.size() % 2 || coordinates.size_bytes() > properties.limits.maxStorageBufferRange)
			throw std::runtime_error("Invalid lightmap coordinate buffer size");
		std::unique_ptr<Graphics::Buffer> buffer = std::make_unique<Buffer>();
		buffer->Create(coordinates.size_bytes(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Access::Write);
		buffer->Write(coordinates.data(), coordinates.size_bytes());
		return Store(std::move(buffer));
	}

	Handle CreateMesh(const VertexData* vertices, size_t count, const uint32_t* indices, size_t indexCount)
	{
		if (!vertices || !count)
			return 0;
		for (size_t i = 0; i < indexCount; ++i)
		{
			if (!indices || indices[i] >= count)
				throw std::runtime_error("Mesh index out of bounds");
		}
		std::unique_ptr<Graphics::Mesh> mesh = std::make_unique<Mesh>();
		mesh->vertices = uint32_t(count);
		mesh->indices = uint32_t(indexCount);
		mesh->indexOffset = count * sizeof(VertexData);
		size_t bytes = mesh->indexOffset + indexCount * sizeof(uint32_t);
		if (trace::enabled)
		{
			++trace::counts.uploads;
			trace::counts.uploadBytes += bytes;
		}
		std::unique_ptr<Graphics::Buffer> staging = std::make_unique<Buffer>();
		staging->Create(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Buffer::Access::Write);
		staging->Write(vertices, mesh->indexOffset);
		if (indexCount)
			staging->Write(indices, bytes - mesh->indexOffset, mesh->indexOffset);
		mesh->data.Create(bytes,
			RayInputFlags() | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
			Buffer::Access::Device);
		Upload([&](VkCommandBuffer cmd)
		{
			VkBufferCopy copy{0, 0, bytes};
			vkCmdCopyBuffer(cmd, staging->buffer, mesh->data.buffer, 1, &copy);
			VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
			vkCmdPipelineBarrier(
				cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
		});
		retiring.push_back(std::move(staging));
		return Store(std::move(mesh));
	}

	// Use a separate mapped mesh per frame slot. beginFrame waits for its previous use.
	void StreamMesh(Handle& slotMesh, const std::vector<VertexData>& vertices, const std::vector<uint32_t>& indices)
	{
		RequireOwner();
		if (!Recording() || vertices.empty())
			return;
		size_t vertexBytes = vertices.size() * sizeof(VertexData);
		size_t bytes = vertexBytes + indices.size() * sizeof(uint32_t);
		if (trace::enabled)
		{
			++trace::counts.streamWrites;
			trace::counts.streamBytes += bytes;
		}
		Graphics::Mesh* mesh = Find<Mesh>(slotMesh);
		if (mesh && mesh->data.mapped && mesh->streamSlot != current.slot)
		{
			throw std::logic_error("Streaming mesh belongs to a different flight");
		}
		if (!mesh || !mesh->data.mapped || mesh->capacity < bytes)
		{
			Destroy(slotMesh);
			std::unique_ptr<Graphics::Mesh> fresh = std::make_unique<Mesh>();
			fresh->streamSlot = current.slot;
			fresh->capacity = std::max<size_t>(4096, bytes + bytes / 2);
			fresh->data.Create(fresh->capacity,
				RayInputFlags() | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
				Buffer::Access::Write);
			mesh = fresh.get();
			slotMesh = Store(std::move(fresh));
		}
		mesh->vertices = uint32_t(vertices.size());
		mesh->indices = uint32_t(indices.size());
		mesh->indexOffset = vertexBytes;
		mesh->data.Write(vertices.data(), vertexBytes);
		if (!indices.empty())
			mesh->data.Write(indices.data(), bytes - vertexBytes, vertexBytes);
	}

	void Destroy(Handle h)
	{
		std::unordered_map<unsigned int, std::unique_ptr<Graphics::Resource>>::iterator it = resources.find(h);
		if (it == resources.end())
			return;
		retiring.emplace_back(std::move(it->second));
		resources.erase(it);
	}

	namespace
	{
		Handle white;

		struct Image
		{
			VkImage image{};
			VmaAllocation allocation{};
			VkImageView view{}, shaded{};
			VkImageAspectFlags aspect{};
			uint32_t levels = 1;
			VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
			~Image()
			{
				if (view)
					vkDestroyImageView(device, view, nullptr);
				if (shaded)
					vkDestroyImageView(device, shaded, nullptr);
				if (image)
					vmaDestroyImage(allocator, image, allocation);
			}

			void Create(VkExtent2D extent, VkFormat format, VkImageUsageFlags usage, bool shadedView = false,
				VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT, const VkFormat* views = colorViews)
			{
				aspect = format == depthFormat ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
				VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
				ci.imageType = VK_IMAGE_TYPE_2D;
				ci.format = format;
				ci.extent = {extent.width, extent.height, 1};
				ci.mipLevels = levels;
				ci.arrayLayers = 1;
				ci.samples = samples;
				ci.usage = usage;
				VkImageFormatListCreateInfo formats{VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO};
				if (shadedView)
				{
					formats.viewFormatCount = 2;
					formats.pViewFormats = views;
					ci.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
					ci.pNext = &formats;
				}
				VmaAllocationCreateInfo ac{};
				ac.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
				VkImage created{};
				Check(vmaCreateImage(allocator, &ci, &ac, &created, &allocation, nullptr), "vmaCreateImage");
				image = created;
				VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
				vi.image = image;
				vi.format = shadedView ? views[0] : format;
				vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
				vi.subresourceRange = {aspect, 0, levels, 0, 1};
				VkImageView createdView{};
				Check(vkCreateImageView(device, &vi, nullptr, &createdView), "vkCreateImageView");
				view = createdView;
				if (!shadedView)
					return;
				vi.format = views[1];
				Check(vkCreateImageView(device, &vi, nullptr, &createdView), "vkCreateImageView(shaded)");
				shaded = createdView;
			}

			void Transition(VkCommandBuffer cmd, VkImageLayout next)
			{
				struct Access
				{
					VkPipelineStageFlags stage;
					VkAccessFlags access;
				};
				auto scope = [](VkImageLayout layout) -> Access
				{
					switch (layout)
					{
						case VK_IMAGE_LAYOUT_UNDEFINED:
							return {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0};
						case VK_IMAGE_LAYOUT_GENERAL:
							return {VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT};
						case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
							return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT};
						case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
							return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT};
						case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
							return {VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
									(computeQueue ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : 0u),
								VK_ACCESS_SHADER_READ_BIT};
						case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
							return {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
								VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
						case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
							// A multisampled depth resolve can also write during color attachment output.
							return {VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
									VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
								VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
									VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
						default:
							throw std::logic_error("Unsupported image transition");
					}
				};
				Access src = scope(layout);
				Access dst = scope(next);
				VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
				barrier.srcAccessMask = src.access;
				barrier.dstAccessMask = dst.access;
				barrier.oldLayout = layout;
				barrier.newLayout = next;
				barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
				barrier.image = image;
				barrier.subresourceRange = {aspect, 0, levels, 0, 1};
				vkCmdPipelineBarrier(cmd, src.stage, dst.stage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
				layout = next;
			}
		};

		struct PanelImage
		{
			Image color;
			VkFramebuffer framebuffer{};
			~PanelImage()
			{
				if (framebuffer)
					vkDestroyFramebuffer(device, framebuffer, nullptr);
			}
		};

		struct MultisampleAttachments
		{
			Image color, depth;
		};

		struct Texture : Resource
		{
			Image color, depth;
			std::unique_ptr<MultisampleAttachments> multisample;
			VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
			int requestedSamples = 1;
			void SetSamples(int requested, int limit, size_t unallocated)
			{
				requestedSamples = requested;
				if (limit <= 1)
					return;
				VkPhysicalDeviceDepthStencilResolveProperties modes{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_STENCIL_RESOLVE_PROPERTIES};
				VkPhysicalDeviceProperties2 details{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &modes};
				vkGetPhysicalDeviceProperties2(gpu, &details);
				if (!(modes.supportedDepthResolveModes & VK_RESOLVE_MODE_SAMPLE_ZERO_BIT))
					return;
				VkFormat format = hdr ? hdrFormat : shadedFormat;
				VkImageFormatProperties colors{}, depths{};
				if (!ImageSupport(gpu, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, colors) || !Fits(extent, colors) ||
					!ImageSupport(gpu, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, depths) || !Fits(extent, depths))
					return;
				const VkPhysicalDeviceLimits& limits = properties.limits;
				const VkSampleCountFlags mask =
					colors.sampleCounts & depths.sampleCounts & limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts;
				const uint64_t bytes = uint64_t(extent.width) * extent.height * (hdr ? 12 : 8);
				const uint64_t remaining = AvailableDeviceBytes();
				for (VkSampleCountFlagBits count : {VK_SAMPLE_COUNT_4_BIT, VK_SAMPLE_COUNT_2_BIT})
				{
					if (int(count) > limit || !(mask & count) || bytes * count * unallocated > remaining)
						continue;
					multisample = std::make_unique<MultisampleAttachments>();
					multisample->color.Create(extent, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, false, count);
					multisample->depth.Create(extent, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, false, count);
					samples = count;
					return;
				}
			}
			VkExtent2D extent;
			VkSampler sampler{};
			VkDescriptorSet ui{};
			uint64_t registration{};
			bool blank = false;
			bool generated = false;
			VkDescriptorPool generatorPool{};
			VkDescriptorSet generatorSet{};
			~Texture()
			{
				if (generatorPool)
					vkDestroyDescriptorPool(device, generatorPool, nullptr);
				if (ui && uiReady && registration == uiGeneration)
				{
					ImGui_ImplVulkan_RemoveTexture(ui);
					--uiTextureCount;
				}
			}
			bool hdr = false, canReadDepth = false, depthOnly = false, colorOnly = false;
			bool copyColor = false, copyDepth = false;
			uint32_t blockBytes = 0;
			Texture() = default;
			Texture(int w, int h, bool nearest, bool target, bool mipmaps = false, bool floating = false, bool sampledDepth = false,
				bool storage = false)
				: hdr(floating)
			{
				if (w < 1 || h < 1)
					throw std::runtime_error("Invalid texture extent");
				extent = {uint32_t(w), uint32_t(h)};
				if (target)
				{
					if (!Fits(extent, imageLimits->framebuffer) || !Fits(extent, imageLimits->target) || !Fits(extent, imageLimits->depth))
						throw std::runtime_error("Unsupported render target extent");
				}
				else if (!Fits(extent, imageLimits->sampled))
					throw std::runtime_error("Unsupported texture extent");
				if (mipmaps && !target)
					color.levels = std::min(uint32_t(std::bit_width(std::max(extent.width, extent.height))), imageLimits->sampled.maxMipLevels);
				if (storage)
				{
					ValidateTextureGenerator(extent.width, extent.height);
					color.Create(extent, colorFormat, generatorUsage);
					generated = true;
				}
				else if (hdr)
				{
					VkImageFormatProperties limits{};
					VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
					copyColor = ImageSupport(gpu, hdrFormat, usage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, limits) && Fits(extent, limits);
					if (copyColor)
						usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
					color.Create(extent, hdrFormat, usage);
				}
				else
				{
					// A blit into an sRGB swapchain decodes the source before encoding the output.
					// Keep sampled views unchanged and match the underlying game image to that conversion.
					const VkFormat format = swap.SurfaceFormat.format;
					const bool srgb = playerOutput && target && (format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB);
					color.Create(extent, srgb ? shadedFormat : colorFormat, target ? targetUsage : sampledUsage, true);
				}
				if (target)
				{
					VkImageUsageFlags depthUsage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
					if (sampledDepth)
						depthUsage |= VK_IMAGE_USAGE_SAMPLED_BIT;
					VkImageFormatProperties limits{};
					copyDepth = ImageSupport(gpu, depthFormat, depthUsage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, limits) && Fits(extent, limits);
					if (copyDepth)
						depthUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
					if (!hdr)
						copyColor = true;
					canReadDepth = sampledDepth;
					depth.Create(extent, depthFormat, depthUsage);
				}
				sampler = nearest ? nearestSampler : linearSampler;
			}
		};

		// Game cameras use the same bottom-up texture coordinates as the Game panel.
		void BlitGame(Handle target)
		{
			Graphics::Texture* t = Find<Texture>(target);
			if (!t)
				throw std::runtime_error("Missing game camera render target.");
			VkImage dst = swap.Frames[swap.FrameIndex].Backbuffer;
			VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
			barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.image = dst;
			barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
			barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
			barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			// Match the acquisition semaphore wait stage before changing swapchain layout.
			vkCmdPipelineBarrier(
				commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
			t->color.Transition(commands, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			VkImageBlit region{};
			region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
			region.srcOffsets[0].y = int(t->extent.height);
			region.srcOffsets[1] = {int(t->extent.width), 0, 1};
			region.dstOffsets[1] = {swap.Width, swap.Height, 1};
			vkCmdBlitImage(commands, t->color.image, t->color.layout, dst, barrier.newLayout, 1, &region, VK_FILTER_NEAREST);
			t->color.Transition(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			barrier.oldLayout = barrier.newLayout;
			barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			barrier.dstAccessMask = 0;
			vkCmdPipelineBarrier(
				commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
		}

		Texture* Sample(Handle h)
		{
			if (Graphics::Texture* t = Find<Texture>(h))
				return t;
			if (!white)
			{
				uint32_t pixel = 0xffffffff;
				white = CreateTexture(1, 1, &pixel);
			}
			return Find<Texture>(white);
		}
	}

	bool IsTexture(Handle h)
	{
		return Find<Texture>(h) != nullptr;
	}
	uint64_t UiTexture(Handle h)
	{
		if (!uiReady)
			return 0;
		Graphics::Texture* t = Sample(h);
		if (!t->ui || t->registration != uiGeneration)
		{
			if (uiTextureCount >= uiTextureLimit)
			{
				Check(VK_ERROR_OUT_OF_POOL_MEMORY, "ImGui texture registration");
			}
			t->ui = ImGui_ImplVulkan_AddTexture(t->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			if (!t->ui)
				throw std::runtime_error("UI sampled image descriptor unavailable");
			++uiTextureCount;
			t->registration = uiGeneration;
		}
		return reinterpret_cast<uint64_t>(t->ui);
	}

	// Generate the chain in one staging allocation. Odd sizes include the last row and column.
	void ReduceMip(const uint8_t* src, uint8_t* dst, int width, int height, bool linear)
	{
		static const std::array<float, 256> decoded = []
		{
			std::array<float, 256> values{};
			for (int i = 0; i < 256; ++i)
			{
				float v = float(i) / 255;
				values[i] = v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
			}
			return values;
		}();
		int w = std::max(width / 2, 1), h = std::max(height / 2, 1);
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				float channels[4]{};
				int count = 0;
				for (int row = y * height / h; row < (y + 1) * height / h; ++row)
				{
					for (int col = x * width / w; col < (x + 1) * width / w; ++col)
					{
						const unsigned char* pixel = src + (size_t(row) * width + col) * 4;
						for (int k = 0; k < 4; ++k)
							channels[k] += linear || k == 3 ? float(pixel[k]) / 255 : decoded[pixel[k]];
						++count;
					}
				}
				for (int k = 0; k < 4; ++k)
				{
					float v = channels[k] / count;
					if (!linear && k != 3)
						v = v <= .0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.f / 2.4f) - .055f;
					*dst++ = uint8_t(std::clamp(v, 0.f, 1.f) * 255 + .5f);
				}
			}
		}
	}

	static void WriteTexture(Texture& texture, const void* rgba, bool linear, bool suppliedMipChain, size_t compressedSize = 0)
	{
		uint32_t w = texture.extent.width;
		uint32_t h = texture.extent.height;
		const size_t texelBytes = texture.hdr ? 8 : 4;
		std::unique_ptr<Graphics::Buffer> staging = std::make_unique<Buffer>();
		std::vector<VkBufferImageCopy> regions(texture.color.levels);
		size_t bytes = 0;
		for (uint32_t i = 0; i < regions.size(); ++i)
		{
			VkBufferImageCopy& region = regions[i];
			region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
			region.imageExtent = {std::max(uint32_t(w) >> i, 1u), std::max(uint32_t(h) >> i, 1u), 1};
			region.bufferOffset = bytes;
			const VkExtent3D& size = region.imageExtent;
			if (texture.blockBytes)
				bytes += size_t((size.width + 3) / 4) * ((size.height + 3) / 4) * texture.blockBytes;
			else
				bytes += size_t(size.width) * size.height * texelBytes;
		}
		if (texture.blockBytes && bytes != compressedSize)
			throw std::invalid_argument("Incomplete or oversized compressed mip chain");
		if (trace::enabled)
		{
			++trace::counts.uploads;
			trace::counts.uploadBytes += bytes;
		}
		staging->Create(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Buffer::Access::Write);
		std::vector<uint8_t> chain;
		if (!suppliedMipChain && regions.size() > 1)
		{
			chain.resize(bytes);
			memcpy(chain.data(), rgba, size_t(w) * h * 4);
			for (size_t i = 1; i < regions.size(); ++i)
			{
				VkBufferImageCopy& prev = regions[i - 1];
				ReduceMip(chain.data() + prev.bufferOffset, chain.data() + regions[i].bufferOffset, prev.imageExtent.width,
					prev.imageExtent.height, linear);
			}
			rgba = chain.data();
		}
		staging->Write(rgba, bytes);
		Upload([&](VkCommandBuffer cmd)
		{
			Image& dst = texture.color;
			dst.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			vkCmdCopyBufferToImage(cmd, staging->buffer, dst.image, dst.layout, uint32_t(regions.size()), regions.data());
			dst.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		});
		retiring.push_back(std::move(staging));
	}

	static Handle UploadTexture(
		std::unique_ptr<Texture> texture, const void* rgba, bool linear, bool suppliedMipChain, size_t compressedSize = 0)
	{
		WriteTexture(*texture, rgba, linear, suppliedMipChain, compressedSize);
		return Store(std::move(texture));
	}

	Handle CreateTexture(int w, int h, const void* rgba, bool nearest, bool mipmaps, bool linear, bool suppliedMipChain)
	{
		if (!rgba)
			return 0;
		return UploadTexture(std::make_unique<Texture>(w, h, nearest, false, mipmaps), rgba, linear, suppliedMipChain);
	}

	Handle CreateCompressedTexture(
		int width, int height, const void* blocks, size_t byteCount, bool bc3, bool nearest, bool mipmaps, bool linear)
	{
		RequireOwner();
		if (!blocks || width <= 0 || height <= 0)
			throw std::invalid_argument("Invalid compressed texture");
		if (!blockCompression)
			return 0;
		const VkFormat(&views)[2] = bc3 ? alphaViews : opaqueViews;
		VkExtent2D extent{uint32_t(width), uint32_t(height)};
		const unsigned int levels = mipmaps ? uint32_t(std::bit_width(std::max(extent.width, extent.height))) : 1u;
		for (VkFormat format : views)
		{
			VkFormatProperties features{};
			VkImageFormatProperties limits{};
			vkGetPhysicalDeviceFormatProperties(gpu, format, &features);
			if (!(features.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ||
				!ImageSupport(gpu, format, sampledUsage, limits, VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) || !Fits(extent, limits) ||
				levels > limits.maxMipLevels || byteCount > limits.maxResourceSize)
				return 0;
		}
		std::unique_ptr<Graphics::Texture> texture = std::make_unique<Texture>();
		texture->extent = extent;
		texture->color.levels = levels;
		texture->blockBytes = bc3 ? 16 : 8;
		texture->color.Create(extent, views[0], sampledUsage, true, VK_SAMPLE_COUNT_1_BIT, views);
		texture->sampler = nearest ? nearestSampler : linearSampler;
		return UploadTexture(std::move(texture), blocks, linear, true, byteCount);
	}

	size_t ValidateRadiance(uint32_t width, uint32_t height)
	{
		RequireOwner();
		VkExtent2D extent{width, height};
		const uint32_t levels = uint32_t(std::bit_width(std::max(extent.width, extent.height)));
		VkImageFormatProperties limits{};
		VkFormatProperties features{};
		vkGetPhysicalDeviceFormatProperties(gpu, hdrFormat, &features);
		if (!(features.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ||
			!ImageSupport(gpu, hdrFormat, sampledUsage, limits) || !Fits(extent, limits) || levels > limits.maxMipLevels)
			throw std::runtime_error("HDR panorama requires a filterable RGBA16F mip chain within device limits");
		size_t expected = 0;
		for (uint32_t i = 0; i < levels; ++i)
			expected += size_t(std::max(extent.width >> i, 1u)) * std::max(extent.height >> i, 1u) * 4;
		if (expected > limits.maxResourceSize / sizeof(uint16_t))
			throw std::runtime_error("HDR panorama mip chain exceeds the device's maximum allocation");
		return expected;
	}

	Handle CreateRadiance(int width, int height, const float* rgba, size_t count)
	{
		using namespace DirectX::PackedVector;
		if (!rgba || width < 1 || height < 1 || count != ValidateRadiance(width, height))
			throw std::invalid_argument("Invalid or incomplete radiance mip chain");
		for (size_t i = 0; i < count; ++i)
		{
			const unsigned int magnitude = std::bit_cast<uint32_t>(rgba[i]) & 0x7fffffffu;
			if (magnitude > std::bit_cast<uint32_t>(65504.f))
				throw std::invalid_argument("Radiance outside finite RGBA16F range");
		}
		std::vector<HALF> packed(count);
		XMConvertFloatToHalfStream(packed.data(), sizeof(HALF), rgba, sizeof(float), count);
		std::unique_ptr<Graphics::Texture> texture = std::make_unique<Texture>();
		texture->extent = {uint32_t(width), uint32_t(height)};
		texture->hdr = true;
		texture->color.levels = uint32_t(std::bit_width(std::max(uint32_t(width), uint32_t(height))));
		texture->color.Create(texture->extent, hdrFormat, sampledUsage);
		texture->sampler = linearSampler;
		return UploadTexture(std::move(texture), packed.data(), true, true);
	}

	Handle CreateRadianceTarget(int width, int height)
	{
		RequireOwner();
		std::unique_ptr<Graphics::Texture> target = std::make_unique<Texture>(width, height, false, true, false, true);
		if (!target->copyColor)
			throw std::runtime_error("This device cannot capture RGBA16F targets.");
		return Store(std::move(target));
	}

	static void ReadColor(Texture& image, void* pixels, size_t bytes)
	{
		RequireReadback();
		Buffer result;
		result.Create(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Read);
		Upload([&](VkCommandBuffer cmd)
		{
			image.color.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			VkBufferImageCopy copy{};
			copy.imageExtent = {image.extent.width, image.extent.height, 1};
			copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
			CopyToHost(cmd, image.color.image, copy, result);
			image.color.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		});
		FinishReadback(result, pixels, bytes);
	}

	std::vector<float> CaptureRadiance(Handle target)
	{
		using namespace DirectX::PackedVector;
		Graphics::Texture* image = Find<Texture>(target);
		if (!image || !image->hdr || !image->copyColor || image->color.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
			throw std::invalid_argument("Radiance capture needs a completed RGBA16F target.");
		std::vector<HALF> packed(size_t(image->extent.width) * image->extent.height * 4);
		ReadColor(*image, packed.data(), packed.size() * sizeof(HALF));
		std::vector<float> linear(packed.size());
		XMConvertHalfToFloatStream(linear.data(), sizeof(float), packed.data(), sizeof(HALF), packed.size());
		return linear;
	}

	static Texture& CameraTarget(Handle handle)
	{
		RequireOwner();
		Graphics::Texture* image = Find<Texture>(handle);
		if (!image || (!image->depth.view && !image->generated) || !image->color.view || image->blockBytes || image->hdr ||
			image->color.levels != 1)
		{
			throw std::invalid_argument("Expected an RGBA8 camera target.");
		}
		return *image;
	}

	static std::vector<uint8_t> ReadTarget(Texture& image)
	{
		if (image.color.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
		{
			throw std::runtime_error("Camera has no rendered frame.");
		}
		std::vector<uint8_t> rgba(size_t(image.extent.width) * image.extent.height * 4);
		ReadColor(image, rgba.data(), rgba.size());
		return rgba;
	}

	std::vector<uint8_t> CaptureTarget(Handle source)
	{
		return ReadTarget(CameraTarget(source));
	}

	void RestoreTarget(Handle target, std::span<const uint8_t> rgba)
	{
		Graphics::Texture& image = CameraTarget(target);
		if (!BetweenFrames())
			throw std::logic_error("Restore targets between frames.");
		if (rgba.size() != size_t(image.extent.width) * image.extent.height * 4)
		{
			throw std::invalid_argument("Camera target dimensions do not match the pixel data.");
		}
		WriteTexture(image, rgba.data(), true, true);
		image.blank = false;
	}

	std::vector<uint8_t> CaptureCamera(Handle handle, int& width, int& height)
	{
		Graphics::Texture& image = CameraTarget(handle);
		std::vector<unsigned char> rgba = ReadTarget(image);
		width = int(image.extent.width);
		height = int(image.extent.height);
		const size_t rowBytes = size_t(width) * 4;
		for (int y = 0; y < height / 2; ++y)
		{
			unsigned char* row = rgba.data() + y * rowBytes;
			std::swap_ranges(row, row + rowBytes, rgba.data() + (height - 1 - y) * rowBytes);
		}
		for (size_t i = 3; i < rgba.size(); i += 4)
		{
			rgba[i] = 255;
		}
		return rgba;
	}

	static VkRenderPass PanelPass(VkFormat format)
	{
		if (panelPass)
			return panelPass;
		VkAttachmentDescription attachment = swap.AttachmentDesc;
		attachment.format = format;
		attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
		VkSubpassDescription subpass{};
		subpass.colorAttachmentCount = 1;
		subpass.pColorAttachments = &ref;
		VkSubpassDependency dependency{VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
		VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
		info.attachmentCount = info.subpassCount = info.dependencyCount = 1;
		info.pAttachments = &attachment;
		info.pSubpasses = &subpass;
		info.pDependencies = &dependency;
		VkRenderPass created{};
		Check(vkCreateRenderPass(device, &info, nullptr, &created), "vkCreateRenderPass");
		panelPass = created;
		return panelPass;
	}

	std::vector<uint8_t> CapturePanel(ImDrawData& panel, int width, int height)
	{
		const VkFormat format = window ? swap.SurfaceFormat.format : colorFormat;
		bool bgra = format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB;
		if (!bgra && format != colorFormat && format != VK_FORMAT_R8G8B8A8_SRGB)
		{
			throw std::runtime_error("Unsupported panel pixel format.");
		}
		if (!uiReady || width < 1 || height < 1 || uint64_t(width) * height > 100000000 || !panel.TotalVtxCount)
		{
			throw std::runtime_error("No readable panel content.");
		}
		// The ImGui backend rotates its own upload buffers. Finish the main and detached
		// submissions before replaying only the selected lists into a cleared image.
		RequireReadback();
		VkExtent2D extent{uint32_t(width), uint32_t(height)};
		VkImageFormatProperties panelLimits{};
		if (!Fits(extent, imageLimits->framebuffer) ||
			!ImageSupport(gpu, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, panelLimits) ||
			!Fits(extent, panelLimits))
		{
			throw std::runtime_error("Unsupported panel extent or transfer format");
		}
		const VkRenderPass pass = PanelPass(format);
		PanelImage target;
		target.color.Create(extent, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
		VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
		fb.renderPass = pass;
		fb.attachmentCount = fb.layers = 1;
		fb.pAttachments = &target.color.view;
		fb.width = extent.width;
		fb.height = extent.height;
		Check(vkCreateFramebuffer(device, &fb, nullptr, &target.framebuffer), "vkCreateFramebuffer");
		Buffer result;
		const size_t bytes = size_t(width) * height * 4;
		std::vector<uint8_t> rgba(bytes);
		result.Create(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Read);
		Upload([&](VkCommandBuffer cmd)
		{
			ImVec4 bg = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
			VkClearValue clear{};
			clear.color = {{bg.x, bg.y, bg.z, 1.f}};
			VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
			begin.renderPass = pass;
			begin.framebuffer = target.framebuffer;
			begin.renderArea.extent = extent;
			begin.clearValueCount = 1;
			begin.pClearValues = &clear;
			vkCmdBeginRenderPass(cmd, &begin, VK_SUBPASS_CONTENTS_INLINE);
			ImGui_ImplVulkan_RenderDrawData(&panel, cmd);
			vkCmdEndRenderPass(cmd);
			target.color.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			target.color.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			VkBufferImageCopy copy{};
			copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
			copy.imageExtent = {extent.width, extent.height, 1};
			CopyToHost(cmd, target.color.image, copy, result);
		});
		FinishReadback(result, rgba.data(), bytes);
		for (size_t i = 0; i < bytes; i += 4)
		{
			if (bgra)
				std::swap(rgba[i], rgba[i + 2]);
			rgba[i + 3] = 255;
		}
		return rgba;
	}

	namespace
	{
		// The view and object sets have one layout for every program. Set 0 therefore
		// stays bound while pipelines change.
		struct SharedLayouts
		{
			VkDescriptorSetLayout block{};
			VkDescriptorSetLayout camera{};
			VkPipelineLayout view{};
#if LIGHTSTEAM_HAS_RAYS
			VkDescriptorSetLayout rayOutput{};
#endif
			~SharedLayouts()
			{
				if (view)
					vkDestroyPipelineLayout(device, view, nullptr);
				if (block)
					vkDestroyDescriptorSetLayout(device, block, nullptr);
				if (camera)
					vkDestroyDescriptorSetLayout(device, camera, nullptr);
#if LIGHTSTEAM_HAS_RAYS
				if (rayOutput)
					vkDestroyDescriptorSetLayout(device, rayOutput, nullptr);
#endif
			}
		};
		std::unique_ptr<SharedLayouts> sharedLayouts;

		const SharedLayouts& Layouts()
		{
			if (sharedLayouts)
				return *sharedLayouts;
			std::unique_ptr<Graphics::SharedLayouts> layouts = std::make_unique<SharedLayouts>();
			VkDescriptorSetLayoutBinding entry{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr};
			VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
			const VkDescriptorSetLayoutBinding objectBindings[] = {entry,
				{1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr}};
			set.bindingCount = uint32_t(std::size(objectBindings));
			set.pBindings = objectBindings;
			Check(vkCreateDescriptorSetLayout(device, &set, nullptr, &layouts->block), "vkCreateDescriptorSetLayout(shared)");
			const VkDescriptorSetLayoutBinding bindings[] = {entry,
				{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
				{2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{3, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{5, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{9, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{10, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{11, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr},
				{12, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr}};
			set.bindingCount = uint32_t(std::size(bindings));
			set.pBindings = bindings;
			Check(vkCreateDescriptorSetLayout(device, &set, nullptr, &layouts->camera), "vkCreateDescriptorSetLayout(camera)");
			VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
			info.setLayoutCount = 1;
			info.pSetLayouts = &layouts->camera;
			Check(vkCreatePipelineLayout(device, &info, nullptr, &layouts->view), "vkCreatePipelineLayout(view)");
#if LIGHTSTEAM_HAS_RAYS
			if (rayQueries && rayVertexWrites)
			{
				VkDescriptorSetLayoutBinding output{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr};
				set.bindingCount = 1;
				set.pBindings = &output;
				Check(vkCreateDescriptorSetLayout(device, &set, nullptr, &layouts->rayOutput), "Ray vertex stream layout");
			}
#endif
			sharedLayouts = std::move(layouts);
			return *sharedLayouts;
		}

		VkPipelineColorBlendAttachmentState BlendState(BlendMode mode)
		{
			VkPipelineColorBlendAttachmentState color{};
			color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
			color.blendEnable = mode != BlendMode::Opaque;
			color.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
			color.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
			if (mode == BlendMode::Additive || mode == BlendMode::AlphaAdditive || mode == BlendMode::Multiply)
			{
				// These operations change radiance without covering the destination.
				color.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
				color.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
			}
			switch (mode)
			{
				case BlendMode::Opaque:
					break;
				case BlendMode::Alpha:
					color.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
					color.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
					break;
				case BlendMode::Premultiplied:
					color.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
					color.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
					break;
				case BlendMode::Additive:
					color.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
					color.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
					break;
				case BlendMode::AlphaAdditive:
					color.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
					color.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
					break;
				case BlendMode::Multiply:
					color.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
					color.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
					break;
			}
			return color;
		}

		VkCullModeFlags CullFlags(CullMode mode)
		{
			switch (mode)
			{
				case CullMode::Off:
					return VK_CULL_MODE_NONE;
				case CullMode::Front:
					return VK_CULL_MODE_FRONT_BIT;
				default:
					return VK_CULL_MODE_BACK_BIT;
			}
		}

		struct Pipeline : Resource
		{
			VkShaderModule stages[2]{};
			std::string entries[2];
			VkDescriptorSetLayout materialLayout{};
			VkPipelineLayout layout{};
			std::map<uint32_t, VkPipeline> variants;
			std::array<uint32_t, 7> inputs{};
			std::vector<TextureField> textures;
			uint32_t bytes{};
			bool usesView{}, usesObject{}, instanced{}, specializesLighting{};
#if LIGHTSTEAM_HAS_RAYS
			bool raySurface{};
#endif
			~Pipeline()
			{
				for (std::pair<const unsigned int, VkPipeline>& keyEntry : variants)
				{
					VkPipeline& pipeline = keyEntry.second;
					vkDestroyPipeline(device, pipeline, nullptr);
				}
				for (VkShaderModule m : stages)
				{
					if (m)
						vkDestroyShaderModule(device, m, nullptr);
				}
				if (layout)
					vkDestroyPipelineLayout(device, layout, nullptr);
				if (materialLayout)
					vkDestroyDescriptorSetLayout(device, materialLayout, nullptr);
			}

			bool HasMaterial() const
			{
				return bytes || !textures.empty();
			}

			void Init(const Program& program)
			{
				inputs = program.inputs;
				textures = program.textures;
				bytes = program.blockSize;
				usesView = program.usesView;
				specializesLighting = program.specializesLighting;
				usesObject = program.usesObject;
				instanced = program.instanced;
				ValidateProgramLimits(bytes, uint32_t(textures.size()), instanced);
				std::vector<VkDescriptorSetLayoutBinding> slots;
				if (bytes)
					slots.push_back(
						{materialBlockBinding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr});
				for (Graphics::TextureField& field : textures)
				{
					slots.push_back({field.binding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr});
					if (field.sampler != unused)
					{
						slots.push_back({field.sampler, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr});
					}
				}
				VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
				set.bindingCount = uint32_t(slots.size());
				set.pBindings = slots.data();
				Check(vkCreateDescriptorSetLayout(device, &set, nullptr, &materialLayout), "vkCreateDescriptorSetLayout");
				VkDescriptorSetLayout sets[4]{Layouts().camera, materialLayout, Layouts().block};
				VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
				pl.setLayoutCount = 3;
				if (program.raySurface)
				{
#if LIGHTSTEAM_HAS_RAYS
					if (!Layouts().rayOutput)
						throw std::runtime_error("Ray vertex streams are unavailable");
					raySurface = true;
					sets[3] = Layouts().rayOutput;
					pl.setLayoutCount = 4;
#else
					throw std::runtime_error("Unexpected ray surface in this player");
#endif
				}
				pl.pSetLayouts = sets;
				Check(vkCreatePipelineLayout(device, &pl, nullptr, &layout), "vkCreatePipelineLayout");
				for (int i = 0; i < 2; ++i)
				{
					const std::vector<unsigned int>& code = i ? program.fragment : program.vertex;
					entries[i] = i ? program.fragmentEntry : program.vertexEntry;
					VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
					module.codeSize = code.size() * sizeof(uint32_t);
					module.pCode = code.data();
					Check(vkCreateShaderModule(device, &module, nullptr, &stages[i]), "vkCreateShaderModule");
				}
			}

			VkPipeline Get(const DrawOptions& options, bool hdr = false, bool caster = false, bool resolve = false,
				VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT, bool depthOnly = false, bool colorOnly = false, bool extended = false)
			{
				const Graphics::RenderState& state = options.state;
				extended = extended && specializesLighting;
				const uint32_t key = uint32_t(state.blend) | (uint32_t(state.cull) << 4) | (state.depthWrite ? 1u << 8 : 0) |
					(options.depthTest ? 1u << 9 : 0) | (options.lines ? 1u << 10 : 0) | (options.surfaceOverlay ? 1u << 11 : 0) |
					(options.writeAlpha ? 1u << 12 : 0) | (options.mirrored ? 1u << 13 : 0) | (options.depthEqual ? 1u << 14 : 0) |
					(hdr ? 1u << 15 : 0) | (caster ? 1u << 16 : 0) | (resolve ? 1u << 17 : 0) | (uint32_t(samples) << 18) |
					(depthOnly ? 1u << 25 : 0) | (colorOnly ? 1u << 26 : 0) | (extended ? 1u << 27 : 0) | (options.maskColor ? 1u << 28 : 0);
				if (std::map<unsigned int, VkPipeline>::iterator it = variants.find(key); it != variants.end())
					return it->second;
				trace::Timer timer{trace::counts.pipelineNs};
				if (trace::enabled)
					++trace::counts.variants;
				VkPipelineShaderStageCreateInfo shaders[2]{};
				for (int i = 0; i < 2; ++i)
				{
					shaders[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
					shaders[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
					shaders[i].module = stages[i];
					shaders[i].pName = entries[i].c_str();
				}
				VkVertexInputBindingDescription bindings[] = {
					{0, sizeof(VertexData), VK_VERTEX_INPUT_RATE_VERTEX}, {1, sizeof(VertexData), VK_VERTEX_INPUT_RATE_VERTEX}};
				constexpr VkFormat formats[] = {VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32_SFLOAT,
					VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT};
				constexpr uint32_t offsets[] = {offsetof(VertexData, position), offsetof(VertexData, normal), offsetof(VertexData, uv),
					offsetof(VertexData, tangent), offsetof(VertexData, color), offsetof(VertexData, uv1), offsetof(VertexData, position)};
				VkVertexInputAttributeDescription attributes[std::size(formats)]{};
				VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
				vi.vertexBindingDescriptionCount = inputs[6] == unused ? 1 : 2;
				vi.pVertexBindingDescriptions = bindings;
				vi.pVertexAttributeDescriptions = attributes;
				for (uint32_t i = 0; i < inputs.size(); ++i)
				{
					if (inputs[i] == unused)
						continue;
					attributes[vi.vertexAttributeDescriptionCount++] = {inputs[i], i == 6 ? 1u : 0u, formats[i], offsets[i]};
				}
				VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
				assembly.topology = options.lines ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
				VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
				viewport.viewportCount = viewport.scissorCount = 1;
				VkDynamicState dynamicStates[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
				VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
				dyn.dynamicStateCount = 2;
				dyn.pDynamicStates = dynamicStates;
				VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
				raster.polygonMode = VK_POLYGON_MODE_FILL;
				raster.lineWidth = 1;
				// Positive viewport height, followed by a vertical flip in the editor image.
				raster.frontFace = options.mirrored ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
				raster.cullMode = CullFlags(state.cull);
				VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
				depth.depthTestEnable = options.depthTest;
				depth.depthWriteEnable = options.depthTest && state.depthWrite;
				depth.depthCompareOp = options.surfaceOverlay ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_LESS;
				if (options.depthEqual)
					depth.depthCompareOp = VK_COMPARE_OP_EQUAL;
				if (resolve && !options.depthEqual)
					depth.depthCompareOp = VK_COMPARE_OP_ALWAYS;
				if (caster)
				{
					// Move sloping casters away from the light by the PCF footprint.
					// A fixed receiver offset alone leaves stripes on grazing surfaces.
					raster.depthBiasEnable = true;
					raster.depthBiasConstantFactor = 1.f;
					raster.depthBiasSlopeFactor = 2.f;
				}
				else if (options.surfaceOverlay && !options.depthEqual)
				{
					raster.depthBiasEnable = true;
					raster.depthBiasConstantFactor = -2.f;
					raster.depthBiasSlopeFactor = -1.f;
				}
				VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
				ms.rasterizationSamples = samples;
				VkPipelineColorBlendAttachmentState color = BlendState(state.blend);
				if (options.writeAlpha)
					color.colorWriteMask |= VK_COLOR_COMPONENT_A_BIT;
				if (options.maskColor)
					color.colorWriteMask = 0;
				VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
				blend.attachmentCount = depthOnly ? 0 : 1;
				blend.pAttachments = &color;
				VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
				rendering.colorAttachmentCount = blend.attachmentCount;
				rendering.pColorAttachmentFormats = hdr ? &hdrFormat : &shadedFormat;
				rendering.depthAttachmentFormat = colorOnly ? VK_FORMAT_UNDEFINED : depthFormat;
				VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering};
				// Fold fog blending and the optional lighting paths into the pipeline.
				// A single lighting bit avoids compiling a variant for every combination.
				const uint32_t values[] = {uint32_t(state.blend), uint32_t(extended)};
				const VkSpecializationMapEntry fields[] = {{0x4c53, 0, sizeof(uint32_t)}, {0x4c54, sizeof(uint32_t), sizeof(uint32_t)}};
				const VkSpecializationInfo settings{2, fields, sizeof(values), values};
				shaders[1].pSpecializationInfo = &settings;
				ci.stageCount = 2;
#if LIGHTSTEAM_HAS_RAYS
				if (raySurface)
				{
					// A strip processes every input vertex, including counts not divisible
					// by three. Only storage writes survive this vertex-only pass.
					assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
					raster.rasterizerDiscardEnable = VK_TRUE;
					ci.stageCount = 1;
				}
#endif
				ci.pStages = shaders;
				ci.pVertexInputState = &vi;
				ci.pInputAssemblyState = &assembly;
				ci.pViewportState = &viewport;
				ci.pRasterizationState = &raster;
				ci.pDepthStencilState = &depth;
				ci.pMultisampleState = &ms;
				ci.pColorBlendState = &blend;
				ci.pDynamicState = &dyn;
				ci.layout = layout;
				VkPipeline pipeline{};
				Check(vkCreateGraphicsPipelines(device, pipelineCache.Handle(), 1, &ci, nullptr, &pipeline), "vkCreateGraphicsPipelines");
				variants.emplace(key, pipeline);
				return pipeline;
			}
		};

		// Each slot has independent descriptor pools and uniform memory.
		struct Batch
		{
			using Images = std::array<std::pair<VkImageView, VkSampler>, maxTextures>;
			using ImageKey = std::pair<VkDescriptorSetLayout, Images>;
			using ImageSets = std::map<ImageKey, VkDescriptorSet>;
			ImageSets sets;
			VkDescriptorSet view{}, object{}, instances{};
			std::map<std::tuple<Handle, Handle, uint32_t>, VkDescriptorSet> lightmaps;
			VkDescriptorPool pool{};
			Buffer data;
			uint32_t writes = 0, used = 0, allocations = 0;
			static constexpr unsigned capacity = 1024 * 1024;
			static constexpr uint32_t maxSets = 256;
			Batch()
			{
				data.Create(capacity, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, Buffer::Access::Write);
				VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, maxSets * 2 + 2},
					{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, maxSets * 3 + 2}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, maxSets},
					{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, maxSets * (maxTextures + 4) + 2},
					{VK_DESCRIPTOR_TYPE_SAMPLER, maxSets * (maxTextures + 2) + 2}};
				VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
				ci.maxSets = maxSets * 3 + 2;
				ci.poolSizeCount = uint32_t(std::size(sizes));
				ci.pPoolSizes = sizes;
				Check(vkCreateDescriptorPool(device, &ci, nullptr, &pool), "vkCreateDescriptorPool");
			}
			~Batch()
			{
				vkDestroyDescriptorPool(device, pool, nullptr);
			}

			VkDescriptorSet Allocate(VkDescriptorSetLayout layout)
			{
				if (trace::enabled)
					++trace::counts.sets;
				VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
				alloc.descriptorPool = pool;
				alloc.descriptorSetCount = 1;
				alloc.pSetLayouts = &layout;
				VkDescriptorSet set{};
				Check(vkAllocateDescriptorSets(device, &alloc, &set), "vkAllocateDescriptorSets");
				++allocations;
				return set;
			}

			VkDescriptorSet CameraSet(VkBuffer storage, VkDeviceSize size, VkImageView shadow, VkImageView environment,
				const VkImageView (&reflections)[2], VkImageView color, VkImageView depth, VkImageView coverage, VkImageView hierarchy,
				VkDescriptorBufferInfo rays)
			{
				const bool shared = !storage && !shadow && !environment && !reflections[0] && !reflections[1] && !color && !depth &&
					!coverage && !hierarchy && !rays.buffer;
				if (!rays.buffer)
					rays = {data.buffer, 0, 32};
				VkDescriptorImageInfo ranges{nullptr, hierarchy ? hierarchy : Sample(0)->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				VkDescriptorImageInfo occlusion{nullptr, coverage ? coverage : Sample(0)->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				VkDescriptorImageInfo opaque{nullptr, color ? color : Sample(0)->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				VkDescriptorImageInfo sceneDepth{nullptr, depth ? depth : Sample(0)->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				if (shared && view)
					return view;
				VkDescriptorSet set = Allocate(Layouts().camera);
				VkDescriptorImageInfo image{nearestClamp, shadow ? shadow : Sample(0)->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				VkDescriptorImageInfo panorama{
					panoramaSampler, environment ? environment : Sample(0)->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				VkDescriptorImageInfo local[2] = {panorama, panorama};
				for (int i = 0; i < 2; ++i)
					if (reflections[i])
						local[i].imageView = reflections[i];
				VkDescriptorBufferInfo uniform{data.buffer, 0, sizeof(ViewData)};
				// The zero-grid branch never reads storage. Bind a valid small range for it.
				VkDescriptorBufferInfo grid{storage ? storage : data.buffer, 0, storage ? size : 16};
				VkWriteDescriptorSet updates[] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1,
													  VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, nullptr, &uniform, nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &grid, nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 2, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &image, nullptr, nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 3, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &image, nullptr, nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 4, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &panorama, nullptr,
						nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 5, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &panorama, nullptr, nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 6, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &local[0], nullptr,
						nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 7, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &local[1], nullptr,
						nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 8, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &opaque, nullptr,
						nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 9, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &sceneDepth, nullptr,
						nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 10, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &occlusion, nullptr,
						nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 11, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ranges, nullptr,
						nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 12, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &rays,
						nullptr}};
				vkUpdateDescriptorSets(device, uint32_t(std::size(updates)), updates, 0, nullptr);
				if (shared)
					view = set;
				return set;
			}

			VkDescriptorSet Block(VkDescriptorSet& fallback, uint32_t range, LightmapBinding lightmap)
			{
				VkDescriptorSet& set = lightmap.atlas ? lightmaps[{lightmap.atlas, lightmap.coordinates, range}] : fallback;
				if (set)
					return set;
				VkDescriptorSet created = Allocate(Layouts().block);
				VkDescriptorBufferInfo buffer{data.buffer, 0, range};
				VkDescriptorImageInfo image{nullptr, Sample(lightmap.atlas)->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				const Graphics::Buffer* stream = Find<Buffer>(lightmap.coordinates);
				VkDescriptorBufferInfo coordinates{stream ? stream->buffer : data.buffer, 0, stream ? VK_WHOLE_SIZE : 16u};
				VkWriteDescriptorSet writes[] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, created, 0, 0, 1,
													 VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, nullptr, &buffer, nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, created, 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &image, nullptr,
						nullptr},
					{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, created, 2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr,
						&coordinates, nullptr}};
				vkUpdateDescriptorSets(device, uint32_t(std::size(writes)), writes, 0, nullptr);
				set = created;
				return set;
			}
		};
		std::array<std::vector<std::unique_ptr<Batch>>, framesInFlight> frameBatches;
		struct ClusterBuffer
		{
			std::unique_ptr<Buffer> data;
			VkDeviceSize capacity = 0;
		};
		std::array<std::vector<ClusterBuffer>, framesInFlight> clusterBuffers;
		size_t clusterIndex = 0;

		void ResetDraws()
		{
			clusterIndex = 0;
			for (std::unique_ptr<Graphics::Batch>& b : frameBatches[slot])
			{
				if (!b->writes)
					break;
				Check(vkResetDescriptorPool(device, b->pool, 0), "vkResetDescriptorPool");
				b->sets.clear();
				b->lightmaps.clear();
				b->view = b->object = b->instances = nullptr;
				b->used = b->writes = b->allocations = 0;
			}
		}

		// All host writes precede the submission. A single flush per used buffer is
		// sufficient even when the allocator selects non-coherent memory.
		void FlushDraws()
		{
			for (std::unique_ptr<Graphics::Batch>& b : frameBatches[slot])
			{
				if (!b->writes)
					break;
				if (b->used)
					Check(vmaFlushAllocation(allocator, b->data.memory, 0, b->used), "vmaFlushAllocation");
			}
		}

		struct Slice
		{
			Batch* batch;
			uint32_t offset;
		};

		// Copy one block into the uniform memory of this frame. The dynamic offset selects it later.
		Slice Write(const void* data, uint32_t bytes, uint32_t minimumRange = 0)
		{
			if (trace::enabled)
				trace::counts.uniformBytes += bytes;
			std::vector<std::unique_ptr<Graphics::Batch>>& batches = frameBatches[slot];
			Batch* batch = nullptr;
			for (std::unique_ptr<Graphics::Batch>& b : batches)
			{
				if (trace::enabled)
					++trace::counts.probes;
				if (b->allocations < Batch::maxSets && b->used + std::max(bytes, minimumRange) <= Batch::capacity)
				{
					batch = b.get();
					break;
				}
			}
			if (!batch)
				batch = batches.emplace_back(std::make_unique<Batch>()).get();
			++batch->writes;
			const uint32_t offset = batch->used;
			if (bytes)
			{
				memcpy(static_cast<uint8_t*>(batch->data.mapped) + offset, data, bytes);
				const uint32_t align = uint32_t(properties.limits.minUniformBufferOffsetAlignment);
				batch->used += (bytes + align - 1) & ~(align - 1);
			}
			return {batch, offset};
		}

		// Cache a sampler per effective wrap and filter combination across all materials.
		VkSampler MaterialSampler(const Texture& texture, TextureSampling settings)
		{
			if (settings == TextureSampling{})
				return texture.sampler;
			const bool point = texture.sampler == nearestSampler || texture.sampler == nearestClamp;
			bool minPoint = point;
			bool mipPoint = point;
			if (settings.minFilter != MinFilter::MatchPointFilter)
			{
				minPoint = settings.minFilter == MinFilter::PointMipPoint || settings.minFilter == MinFilter::PointMipLinear;
				mipPoint = settings.minFilter == MinFilter::PointMipPoint || settings.minFilter == MinFilter::LinearMipPoint;
			}
			const bool anisotropic =
				settings.anisotropic && materialAnisotropy > 1.f && texture.color.levels > 1 && !point && !minPoint && !mipPoint;
			const int filter = anisotropic ? 8 : int(point) + 2 * int(minPoint) + 4 * int(mipPoint);
			constexpr VkSamplerAddressMode modes[] = {
				VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT};
			const unsigned int u = unsigned(settings.wrapU);
			const unsigned int v = unsigned(settings.wrapV);
			if (u >= std::size(modes) || v >= std::size(modes))
				return texture.sampler;
			VkSampler& sampler = materialSamplers[u][v][filter];
			if (sampler)
				return sampler;

			VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
			info.addressModeU = modes[u];
			info.addressModeV = modes[v];
			info.maxLod = VK_LOD_CLAMP_NONE;
			info.magFilter = point ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
			info.minFilter = minPoint ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
			info.mipmapMode = mipPoint ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
			info.anisotropyEnable = anisotropic;
			info.maxAnisotropy = anisotropic ? materialAnisotropy : 1.f;
			VkSampler created{};
			Check(vkCreateSampler(device, &info, nullptr, &created), "vkCreateSampler(material)");
			sampler = created;
			return sampler;
		}

		// Textures and layout identify the immutable set for this frame slot and uniform buffer.
		VkDescriptorSet MaterialSet(Batch& batch, const Pipeline& p, const std::vector<TextureBinding>& textures)
		{
			Batch::Images views{};
			for (size_t i = 0; i < p.textures.size(); ++i)
			{
				const Graphics::TextureBinding binding = i < textures.size() ? textures[i] : TextureBinding{};
				Graphics::Texture* texture = Sample(binding.texture);
				if (binding.depth)
				{
					if (!texture->depth.view || texture->depth.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
						throw std::logic_error("Depth sampling requires a completed capture");
					views[i] = {texture->depth.view, nearestClamp};
				}
				else
				{
					const VkImageView image =
						binding.linear || texture->hdr || texture->generated ? texture->color.view : texture->color.shaded;
					views[i] = {image, binding.filteredClamp ? linearClamp : MaterialSampler(*texture, binding.sampling)};
				}
			}
			const Batch::ImageKey key = std::make_pair(p.materialLayout, views);
			if (Batch::ImageSets::iterator it = batch.sets.find(key); it != batch.sets.end())
			{
				if (trace::enabled)
					++trace::counts.hits;
				return it->second;
			}
			VkDescriptorSet set = batch.Allocate(p.materialLayout);
			VkDescriptorBufferInfo buffer{batch.data.buffer, 0, p.bytes};
			VkDescriptorImageInfo images[maxTextures]{};
			std::vector<VkWriteDescriptorSet> writes;
			auto add = [&](uint32_t binding, VkDescriptorType type, const VkDescriptorImageInfo* image, const VkDescriptorBufferInfo* block)
			{
				writes.push_back({VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, 1, type, image, block, nullptr});
			};
			if (p.bytes)
				add(materialBlockBinding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, nullptr, &buffer);
			for (size_t i = 0; i < p.textures.size(); ++i)
			{
				images[i] = {views[i].second, views[i].first, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				add(p.textures[i].binding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &images[i], nullptr);
				if (p.textures[i].sampler != unused)
					add(p.textures[i].sampler, VK_DESCRIPTOR_TYPE_SAMPLER, &images[i], nullptr);
			}
			vkUpdateDescriptorSets(device, uint32_t(writes.size()), writes.data(), 0, nullptr);
			batch.sets.emplace(key, set);
			return set;
		}
	}

	Handle CreateProgram(const Program& program)
	{
		if (!program.generator.empty())
		{
			std::unique_ptr<Graphics::StoragePipeline> pipeline = std::make_unique<StoragePipeline>();
			if (computeQueue)
				pipeline->Create(
					program.generator.data(), program.generator.size() * sizeof(uint32_t), "LS_Generate", VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
			return Store(std::move(pipeline));
		}
		std::unique_ptr<Graphics::Pipeline> pipeline = std::make_unique<Pipeline>();
		pipeline->Init(program);
		pipeline->Get({});
		return Store(std::move(pipeline));
	}

	namespace
	{
		DrawCounts counts;
		Texture* activeTarget;
		Handle activeHandle;
		VkRect2D activeArea{};
		bool viewBound;
		bool extendedLighting;
		// CopyOpaque suspends only the current view. Its transparent draws reuse
		// exactly the grid selected for opaque drawing, including device fallbacks.
		VkDescriptorBufferInfo opaqueGrid{};
		bool opaqueDirect = false;
		Handle fullscreenTriangle{};
		struct TargetPass
		{
			Handle parent = 0;
			VkRect2D area{};
			std::array<Handle, framesInFlight> targets{};
			std::array<Handle, framesInFlight> alternate{};
			std::array<bool, framesInFlight> used{}, switched{};
		};
		// The clean pass continues a layer after its effects. Only one of the two is open.
		TargetPass layerPass, cleanPass, shadowPass, effectPass, nextEffectPass, finalPass, pickPass, inkPass, occlusionPass;
#if LIGHTSTEAM_HAS_POLYX
		TargetPass probePass, eyePass;
#endif
		TargetPass motionPass;
		TargetPass ambientPass, depthRangePass, coarseDepthPass, reflectionPass;
		uint64_t shadowRevision[framesInFlight]{};
		uint64_t nextRevision = 0;
		std::array<TargetPass, 5> bloomPasses;

		struct Snapshot
		{
			Handle image = 0;
			bool used = false;
		};

		struct InputCache
		{
			// A main camera and portrait can alternate extents without reallocating.
			std::array<Snapshot, 2> color{}, depth{};
		};
		std::array<InputCache, framesInFlight> inputCache;

		// Once the flight fence signals, discard targets unused on the last visit to this slot.
		void ReleaseUnusedInputs()
		{
			Graphics::InputCache& cache = inputCache[slot];
			for (std::array<Graphics::Snapshot, 2>* images : {&cache.color, &cache.depth})
			{
				for (Graphics::Snapshot& snapshot : *images)
				{
					if (!snapshot.used)
						Destroy(std::exchange(snapshot.image, 0));
					snapshot.used = false;
				}
			}
			// A second extent is useful while cameras alternate. Release it once
			// resolution settles, even if the primary target still draws every frame.
			auto release = [](TargetPass& pass)
			{
				if (!std::exchange(pass.used[slot], false))
				{
					Destroy(std::exchange(pass.targets[slot], 0));
					if (&pass == &shadowPass)
						shadowRevision[slot] = 0;
				}
				if (!std::exchange(pass.switched[slot], false))
					Destroy(std::exchange(pass.alternate[slot], 0));
			};
			// Reflection images and temporal history have separate component owners.
			for (TargetPass* pass : {&layerPass, &cleanPass, &shadowPass, &effectPass, &nextEffectPass, &finalPass, &pickPass, &inkPass,
					 &occlusionPass, &motionPass, &ambientPass, &depthRangePass, &coarseDepthPass})
				release(*pass);
#if LIGHTSTEAM_HAS_POLYX
			release(probePass);
			release(eyePass);
#endif
			for (Graphics::TargetPass& level : bloomPasses)
				release(level);
		}
		Handle layerInk = 0;
		bool writeCoverage = false;
	}

	Handle CreateTarget(int width, int height, bool nearest, bool clamp)
	{
		std::unique_ptr<Graphics::Texture> image = std::make_unique<Texture>(width, height, nearest, true);
		if (clamp)
			image->sampler = nearest ? nearestClamp : linearClamp;
		// The initial clear also covers every subsequent frame of an empty camera.
		image->blank = true;
		Upload([&](VkCommandBuffer cmd)
		{
			image->color.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			VkClearColorValue clear{{0.5f, 0.5f, 0.5f, 1}};
			VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
			vkCmdClearColorImage(cmd, image->color.image, image->color.layout, &clear, 1, &range);
			image->color.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		});
		return Store(std::move(image));
	}

	Handle CreateGeneratedTarget(int width, int height, bool nearest, bool clamp)
	{
		RequireOwner();
		std::unique_ptr<Graphics::Texture> texture = std::make_unique<Texture>(width, height, nearest, false, false, false, false, true);
		if (clamp)
			texture->sampler = nearest ? nearestClamp : linearClamp;
		return Store(std::move(texture));
	}

	bool GenerateTexture(Handle program, Handle target, float time, float parameter)
	{
		RequireOwner();
		Graphics::StoragePipeline* pipeline = Find<StoragePipeline>(program);
		Graphics::Texture* texture = Find<Texture>(target);
		if (!Recording() || !pipeline || !pipeline->pipeline || !texture || !texture->generated)
			return false;
		const VkExtent2D& size = texture->extent;
		uint32_t x = (size.width + 7) / 8, y = (size.height + 7) / 8;
		if (x > properties.limits.maxComputeWorkGroupCount[0] || y > properties.limits.maxComputeWorkGroupCount[1])
			return false;
		if (!texture->generatorSet)
		{
			VkDescriptorPoolSize binding{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1};
			VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
			info.poolSizeCount = info.maxSets = 1;
			info.pPoolSizes = &binding;
			VkDescriptorPool pool{};
			Check(vkCreateDescriptorPool(device, &info, nullptr, &pool), "Generate texture pool");
			VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
			alloc.descriptorPool = pool;
			alloc.descriptorSetCount = 1;
			alloc.pSetLayouts = &pipeline->set;
			VkResult status = vkAllocateDescriptorSets(device, &alloc, &texture->generatorSet);
			if (status != VK_SUCCESS)
				vkDestroyDescriptorPool(device, pool, nullptr);
			Check(status, "Generate texture descriptor");
			texture->generatorPool = pool;
			VkDescriptorImageInfo image{nullptr, texture->color.view, VK_IMAGE_LAYOUT_GENERAL};
			VkWriteDescriptorSet update{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, texture->generatorSet, 0, 0, 1,
				VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &image, nullptr, nullptr};
			vkUpdateDescriptorSets(device, 1, &update, 0, nullptr);
		}
		Upload([&](VkCommandBuffer cmd)
		{
			struct Constants
			{
				VkExtent2D size;
				float time, parameter;
			} constants{size, time, parameter};
			static_assert(sizeof(Constants) == 16);
			texture->color.Transition(cmd, VK_IMAGE_LAYOUT_GENERAL);
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline->pipeline);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline->layout, 0, 1, &texture->generatorSet, 0, nullptr);
			vkCmdPushConstants(cmd, pipeline->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants), &constants);
			vkCmdDispatch(cmd, x, y, 1);
			texture->color.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		});
		return true;
	}

	static void OpenTarget(Handle h, bool empty, bool resume)
	{
		RequireOwner();
		if (!Recording())
			return;
		Graphics::Texture* target = Find<Texture>(h);
		if (!target || (!target->depth.view && !target->colorOnly) || activeTarget)
			throw std::runtime_error("Invalid render target");
		if (empty && target->blank)
			return;
		if (!resume)
			target->blank = true;
		activeTarget = target;
		activeHandle = h;
		activeArea = {{0, 0}, target->extent};
		boundPipeline = nullptr;
		boundMesh = nullptr;
		boundMaterial = {};
		viewBound = false;
		if (trace::enabled)
		{
			++trace::counts.targets;
			fprintf(stderr, "RENDER1 target session=%llu attempt=%llu slot=%u handle=%u extent=%ux%u\n", trace::session, trace::attempt, slot,
				h, target->extent.width, target->extent.height);
		}
		if (!target->depthOnly)
			target->color.Transition(commands, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		if (!target->colorOnly)
			target->depth.Transition(commands, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
		VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
		color.imageView = target->hdr ? target->color.view : target->color.shaded;
		color.imageLayout = target->color.layout;
		color.loadOp = resume ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
		color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		// The shaded view stores this linear value as the same mid gray as the initial clear.
		color.clearValue.color = {{0.2140411f, 0.2140411f, 0.2140411f, 1.0f}};
		// A zero-length decoded normal asks ray lighting to reconstruct the
		// geometric normal from depth for this receiver alone.
		if (h == occlusionPass.targets[slot])
			color.clearValue.color = {{.5f, .5f, .5f, 0.f}};
		VkRenderingAttachmentInfo depth = color;
		depth.imageView = target->depth.view;
		depth.imageLayout = target->depth.layout;
		depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		depth.clearValue.depthStencil = {1, 0};
		if (Graphics::MultisampleAttachments* ms = target->multisample.get())
		{
			// Retain the multisampled surfaces too. A nested shadow pass resumes this layer with LOAD.
			ms->color.Transition(commands, color.imageLayout);
			ms->depth.Transition(commands, depth.imageLayout);
			color.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
			color.resolveImageView = color.imageView;
			color.resolveImageLayout = color.imageLayout;
			color.imageView = ms->color.view;
			depth.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
			depth.resolveImageView = depth.imageView;
			depth.resolveImageLayout = depth.imageLayout;
			depth.imageView = ms->depth.view;
		}
		VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
		info.renderArea.extent = target->extent;
		info.layerCount = 1;
		info.colorAttachmentCount = target->depthOnly ? 0 : 1;
		info.pColorAttachments = &color;
		info.pDepthAttachment = target->colorOnly ? nullptr : &depth;
		vkCmdBeginRendering(commands, &info);
		VkViewport viewport{0, 0, float(target->extent.width), float(target->extent.height), 0, 1};
		vkCmdSetViewport(commands, 0, 1, &viewport);
		vkCmdSetScissor(commands, 0, 1, &info.renderArea);
	}

	void BeginTarget(Handle h, bool empty)
	{
		writeCoverage = false;
		OpenTarget(h, empty, false);
	}

	void SetWriteCoverage(bool enabled)
	{
		writeCoverage = enabled;
	}

	DrawCounts Counts()
	{
		return counts;
	}

	void Viewport(int x, int y, int width, int height, const float* clearColor, bool clearDepth)
	{
		RequireOwner();
		if (!Recording() || !activeTarget)
			return;
		// Camera output is sampled bottom-up, screen coordinates are top-down.
		int bottom = int(activeTarget->extent.height) - y - height;
		VkRect2D area{{x, bottom}, {uint32_t(width), uint32_t(height)}};
		activeArea = area;
		VkViewport viewport{float(x), float(bottom), float(width), float(height), 0, 1};
		vkCmdSetViewport(commands, 0, 1, &viewport);
		vkCmdSetScissor(commands, 0, 1, &area);
		VkClearAttachment attachments[2]{};
		uint32_t count = 0;
		if (clearColor && !activeTarget->depthOnly)
		{
			VkClearAttachment& color = attachments[count++];
			color.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			std::copy_n(clearColor, 4, color.clearValue.color.float32);
			activeTarget->blank = false;
		}
		if (clearDepth && !activeTarget->colorOnly)
		{
			VkClearAttachment& depth = attachments[count++];
			depth.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
			depth.clearValue.depthStencil = {1, 0};
		}
		VkClearRect rect{area, 0, 1};
		if (count)
			vkCmdClearAttachments(commands, count, attachments, 1, &rect);
	}

	static void TraceAttachments(const char* operation, Handle id, const Texture& target)
	{
		if (!trace::enabled)
			return;
		VkDeviceSize bytes = 0;
		auto count = [&](const Image& image)
		{
			if (!image.allocation)
				return;
			VmaAllocationInfo info{};
			vmaGetAllocationInfo(allocator, image.allocation, &info);
			bytes += info.size;
		};
		count(target.color);
		count(target.depth);
		if (Graphics::MultisampleAttachments* ms = target.multisample.get())
		{
			count(ms->color);
			count(ms->depth);
		}
		// The same allocation can resume in several passes. Report its identity
		// so a profiler can count each target once rather than summing its uses.
		fprintf(stderr, "RENDER1 attachments session=%llu attempt=%llu op=%s target=%u bytes=%llu\n", trace::session, trace::attempt, operation,
			id, static_cast<unsigned long long>(bytes));
	}

	void EndTarget()
	{
		RequireOwner();
		if (!Recording() || !activeTarget)
			return;
		vkCmdEndRendering(commands);
		if (!activeTarget->depthOnly)
			activeTarget->color.Transition(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		const char* operation = "camera";
		if (activeHandle == shadowPass.targets[slot])
			operation = "shadow";
		else if (activeHandle == inkPass.targets[slot])
			operation = "ink";
		else if (activeHandle == motionPass.targets[slot])
			operation = "motion";
		else if (activeHandle == occlusionPass.targets[slot])
			operation = "occlusionDepth";
		else if (activeHandle == ambientPass.targets[slot])
			operation = "ambientOcclusion";
		else if (activeHandle == depthRangePass.targets[slot] || activeHandle == coarseDepthPass.targets[slot])
			operation = "depthRange";
		else if (activeHandle == reflectionPass.targets[slot])
			operation = "reflection";
		else if (activeTarget->colorOnly)
			operation = "bloom";
		else if (activeHandle == pickPass.targets[slot])
			operation = "picking";
#if LIGHTSTEAM_HAS_POLYX
		else if (activeHandle == eyePass.targets[slot])
			operation = "eyeCapture";
		else if (activeHandle == probePass.targets[slot])
			operation = "probe";
#endif
		else if (activeHandle == layerPass.targets[slot] || activeHandle == cleanPass.targets[slot])
			operation = "layer";
		else if (activeHandle == effectPass.targets[slot] || activeHandle == nextEffectPass.targets[slot] ||
			activeHandle == finalPass.targets[slot])
			operation = "effect";
		TraceAttachments(operation, activeHandle, *activeTarget);
		flights[slot].graphicsTimes.Mark(commands, operation, activeHandle);
		activeTarget = nullptr;
	}

	static Handle PrepareTarget(TargetPass& pass, int width, int height, bool shadow, int requested, bool colorOnly)
	{
		unsigned int& handle = pass.targets[slot];
		unsigned int& alternate = pass.alternate[slot];
		auto matches = [&](Handle candidate)
		{
			const Graphics::Texture* image = Find<Texture>(candidate);
			return image && (&pass != &occlusionPass || image->depthOnly == shadow) && image->extent.width == width &&
				image->extent.height == height && image->requestedSamples == requested;
		};
		pass.used[slot] = true;
		if (!matches(handle))
		{
			pass.switched[slot] = true;
			if (matches(alternate))
				std::swap(handle, alternate);
		}
		if (!matches(handle))
		{
			VkImageFormatProperties supported{};
			const VkExtent2D extent{uint32_t(width), uint32_t(height)};
			const bool hdr = !shadow && Fits(extent, imageLimits->hdr);
			const bool readable = shadow ||
				(!colorOnly &&
					ImageSupport(gpu, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, supported) &&
					Fits({uint32_t(width), uint32_t(height)}, supported));
			std::unique_ptr<Texture> next;
			if (colorOnly)
			{
				next = std::make_unique<Texture>();
				next->extent = extent;
				next->hdr = hdr;
				next->colorOnly = true;
				next->color.Create(
					extent, hdr ? hdrFormat : colorFormat, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, !hdr);
			}
			else if (&pass == &pickPass)
				next = std::make_unique<Texture>(width, height, true, true);
			else if (&pass == &shadowPass || (&pass == &occlusionPass && shadow))
			{
				next = std::make_unique<Texture>();
				next->extent = {uint32_t(width), uint32_t(height)};
				next->canReadDepth = true;
				// Shadows only need depth, even when nested in a multisampled layer.
				next->depthOnly = true;
				next->depth.Create(next->extent, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
			}
			else
				next = std::make_unique<Texture>(width, height, true, true, false, hdr, readable);
			// Available memory excludes earlier flights. Budget only the missing
			// attachments and keep the same effective sample count across frames.
			size_t unallocated = framesInFlight;
			int limit = requested;
			if (requested > 1)
			{
				for (size_t i = 0; i < framesInFlight; ++i)
				{
					if (i == slot)
						continue;
					unsigned int peer = matches(pass.targets[i]) ? pass.targets[i] : pass.alternate[i];
					if (!matches(peer))
						continue;
					--unallocated;
					limit = std::min(limit, int(Find<Texture>(peer)->samples));
				}
			}
			next->SetSamples(requested, limit, unallocated);
			if (int(next->samples) < limit)
			{
				// Replace larger peers on their next safe reuse after a budget drop.
				for (size_t i = 0; i < framesInFlight; ++i)
				{
					for (unsigned int peer : {pass.targets[i], pass.alternate[i]})
					{
						if (matches(peer))
							Find<Texture>(peer)->requestedSamples = 0;
					}
				}
			}
			next->sampler = nearestClamp;
			const Handle replacement = Store(std::move(next));
			// A second extent prevents allocation churn when a portrait and the main view
			// alternate every frame. Avoid retaining oversized targets after downsizing.
			Destroy(alternate);
			alternate = 0;
			Graphics::Texture* old = Find<Texture>(handle);
			if (old && uint64_t(old->extent.width) * old->extent.height <= 4096 * 1024)
				alternate = handle;
			else
				Destroy(handle);
			handle = replacement;
		}
		return handle;
	}

	// Each private pass closes the current dynamic rendering scope. The parent color and
	// depth are stored and loaded again with attachment barriers before continuing the stack.
	static void BeginPrivate(TargetPass& pass, int width, int height, bool shadow, int requested = 1)
	{
		RequireOwner();
		if (!Recording() || (!activeTarget && &pass != &pickPass) || pass.parent)
			throw std::logic_error("Invalid private camera pass");
		const Handle handle = PrepareTarget(
			pass, width, height, shadow, requested, &pass == &ambientPass || &pass == &depthRangePass || &pass == &coarseDepthPass);
		pass.parent = activeTarget ? activeHandle : 0;
		pass.area = activeArea;
		EndTarget();
		OpenTarget(handle, false, &pass == &inkPass && handle == layerInk);
	}

	static void ResumeTarget(Handle target, const VkRect2D& rect)
	{
		EndTarget();
		OpenTarget(target, false, true);
		Viewport(rect.offset.x, int(activeTarget->extent.height - rect.extent.height) - rect.offset.y, int(rect.extent.width),
			int(rect.extent.height), nullptr, false);
	}

	static void ClosePrivate(TargetPass& pass)
	{
		if (!pass.parent || pass.targets[slot] != activeHandle)
			throw std::logic_error("Unmatched private camera pass");
		ResumeTarget(std::exchange(pass.parent, 0), pass.area);
	}

	namespace
	{
		struct PixelReadback : Resource
		{
			Buffer pixel;
			size_t count = 0;
			uint64_t submitted = 0;
		};
	}

	void BeginPick(int x, int y, int width, int height, int columns, int rows)
	{
		if (x < 0 || y < 0 || x >= width || y >= height || columns <= 0 || rows <= 0 || columns > width - x || rows > height - y ||
			!Fits({uint32_t(width), uint32_t(height)}, imageLimits->framebuffer))
			throw std::invalid_argument("Visual pick falls outside the camera raster");
		BeginPrivate(pickPass, columns, rows, true);
		const float empty[4]{};
		Viewport(0, 0, columns, rows, empty, true);
		// Keep the scissor inside the region. Translate the full projection to preserve
		// derivatives, cutouts and the original camera coordinates in LS_Raster.
		VkViewport viewport{-float(x), -float(y), float(width), float(height), 0, 1};
		vkCmdSetViewport(commands, 0, 1, &viewport);
		activeArea = {{-x, -y}, {uint32_t(width), uint32_t(height)}};
	}

	Handle EndPick()
	{
		RequireOwner();
		if (!activeTarget || pickPass.targets[slot] != activeHandle)
			throw std::logic_error("No active visual pick");
		Image& image = activeTarget->color;
		const VkExtent2D extent = activeTarget->extent;
		EndTarget();
		std::unique_ptr<Graphics::PixelReadback> readback = std::make_unique<PixelReadback>();
		readback->submitted = current.serial;
		readback->count = size_t(extent.width) * extent.height;
		readback->pixel.Create(readback->count * sizeof(uint32_t), VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Read);
		image.Transition(commands, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		VkBufferImageCopy copy{};
		copy.imageExtent = {extent.width, extent.height, 1};
		copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		CopyToHost(commands, image.image, copy, readback->pixel);
		if (pickPass.parent)
			ClosePrivate(pickPass);
		return Store(std::move(readback));
	}

	bool PickResult(Handle pending, std::span<const uint32_t>& pixels)
	{
		RequireOwner();
		Graphics::PixelReadback* readback = Find<PixelReadback>(pending);
		if (!readback)
		{
			pixels = {};
			return true;
		}
		if (completedSerial < readback->submitted)
			return false;
		Graphics::Buffer& buffer = readback->pixel;
		Check(vmaInvalidateAllocation(allocator, buffer.memory, 0, readback->count * sizeof(uint32_t)), "vmaInvalidateAllocation(pick)");
		pixels = {static_cast<const uint32_t*>(buffer.mapped), readback->count};
		return true;
	}

	void BeginReflection(Handle image, bool preserve)
	{
		RequireOwner();
		if (!Recording() || !activeTarget || reflectionPass.parent || !Find<Texture>(image))
			throw std::logic_error("Invalid reflection pass");
		reflectionPass.parent = activeHandle;
		reflectionPass.area = activeArea;
		reflectionPass.targets[slot] = image;
		EndTarget();
		OpenTarget(image, false, preserve);
	}

	void EndReflection()
	{
		ClosePrivate(reflectionPass);
		reflectionPass.targets[slot] = 0;
	}

	uint64_t ShadowRevision()
	{
		return shadowRevision[slot];
	}

	bool BeginShadow(int size, bool preserve)
	{
		VkImageFormatProperties supported{};
		if (!Fits({uint32_t(size), uint32_t(size)}, imageLimits->framebuffer))
			return false;
		if (!ImageSupport(gpu, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, supported) ||
			!Fits({uint32_t(size), uint32_t(size)}, supported))
			return false;
		if (preserve)
		{
			unsigned int target = shadowPass.targets[slot];
			Graphics::Texture* image = Find<Texture>(target);
			if (!image || image->extent.width != size || image->extent.height != size)
				throw std::logic_error("Stale shadow atlas");
			shadowPass.used[slot] = true;
			shadowPass.parent = activeHandle;
			shadowPass.area = activeArea;
			EndTarget();
			OpenTarget(target, false, true);
		}
		else
			BeginPrivate(shadowPass, size, size, true);
		shadowRevision[slot] = ++nextRevision;
		return true;
	}

	static void EndDepthPass(TargetPass& pass)
	{
		if (!pass.parent)
			return;
		Graphics::Texture* target = activeTarget;
		EndTarget();
		target->depth.Transition(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		ClosePrivate(pass);
	}

	void EndShadow()
	{
		EndDepthPass(shadowPass);
	}

	Handle BeginOcclusionDepth(int width, int height, bool captureSurface)
	{
		VkImageFormatProperties supported{};
		const VkExtent2D extent{uint32_t(width), uint32_t(height)};
		if (!Fits(extent, imageLimits->framebuffer) ||
			!ImageSupport(gpu, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, supported) ||
			!Fits(extent, supported))
			return 0;
		BeginPrivate(occlusionPass, width, height, !captureSurface);
		return activeHandle;
	}

	void EndOcclusionDepth()
	{
		EndDepthPass(occlusionPass);
	}

	static void RecordDraw(Handle mesh, Handle program, const DrawOptions& options, const MaterialBinding& material, const ObjectData* object,
		const InstanceData* instances, VkDescriptorSet raySet);

#if LIGHTSTEAM_HAS_RAYS
#include "Pipelines/RayTracing/GraphicsRays.inl"
#else
	bool RayQueriesSupported()
	{
		return false;
	}

	static VkDescriptorBufferInfo RayBuffer(Handle)
	{
		// The shared Forward+ descriptor layout uses a fallback buffer without a ray pass.
		return {};
	}
#endif

	Handle FilterOcclusion(Handle depth, const ViewData& view)
	{
		RequireOwner();
		const Graphics::Texture* source = Find<Texture>(depth);
		if (!source || (view.occlusion[0] <= 0 && view.detail[1] <= 0) || view.occlusion[2] > 8)
			return depth;
		// Lower sample counts use a quarter of the receivers. Keep full-resolution
		// evaluation for high quality, tiny targets and devices without floating point layers.
		if (source->extent.width < 2 || source->extent.height < 2)
			return depth;
		const VkExtent2D size{(source->extent.width + 1) / 2, (source->extent.height + 1) / 2};
		if (!Fits(size, imageLimits->hdr))
			return depth;
		Shader* shader = ShaderManager::Find(Shader::occlusion);
		if (!shader)
			throw std::runtime_error("Missing built-in occlusion shader");
		const Graphics::Handle program = shader->Handle();
		const Handle triangle = ScreenTriangle();
		BeginPrivate(ambientPass, int(size.width), int(size.height), false);
		try
		{
			SetView(view, {}, {}, {}, {0, 0, depth});
			DrawOptions options;
			options.depthTest = false;
			options.state.cull = CullMode::Off;
			Draw(triangle, program, options, BindMaterial(program, {}, {}));
		}
		catch (...)
		{
			ClosePrivate(ambientPass);
			throw;
		}
		ClosePrivate(ambientPass);
		return ambientPass.targets[slot];
	}

	Handle BuildDepthRange(Handle depth, const ViewData& view)
	{
		const Graphics::Texture* source = Find<Texture>(depth);
		if (!source)
			return 0;
		// Stack the first four levels vertically. Each pass samples the previous
		// target and preserves its finer levels, with no attachment feedback.
		const uint32_t first = (source->extent.height + 3) / 4;
		const VkExtent2D size{(source->extent.width + 3) / 4, first + (first + 3) / 4 + (first + 15) / 16 + (first + 63) / 64};
		if (!Fits(size, imageLimits->hdr))
			return 0;
		Shader* shader = ShaderManager::Find(Shader::depthRange);
		if (!shader)
			return 0;
		const Graphics::Handle program = shader->Handle();
		const Handle triangle = ScreenTriangle();
		Handle previous = 0;
		Graphics::ViewData reduction = view;
		uint32_t start = 0;
		for (uint32_t level = 0; level < 4; ++level)
		{
			Graphics::TargetPass& pass = level % 2 ? coarseDepthPass : depthRangePass;
			BeginPrivate(pass, int((source->extent.width + 3) / 4), int(size.height), false);
			try
			{
				reduction.sceneInputs[3] = float(start);
				SetView(reduction, {}, {}, {}, {0, depth, 0, previous});
				DrawOptions options;
				options.depthTest = false;
				options.state.cull = CullMode::Off;
				Draw(triangle, program, options, BindMaterial(program, {}, {}));
			}
			catch (...)
			{
				ClosePrivate(pass);
				throw;
			}
			ClosePrivate(pass);
			previous = pass.targets[slot];
			reduction.detail[0] = float(start);
			// SetView clears detail.y when no contact-shadow texture is bound.
			const uint32_t scale = 4u << (level * 2);
			reduction.detail[2] = float((source->extent.width + scale - 1) / scale);
			start += (source->extent.height + scale - 1) / scale;
		}
		return previous;
	}

	static Handle PrepareSnapshot(std::array<Snapshot, 2>& images, VkExtent2D size, VkFormat format)
	{
		for (Graphics::Snapshot& entry : images)
		{
			Graphics::Texture* old = Find<Texture>(entry.image);
			if (old && old->extent.width == size.width && old->extent.height == size.height && old->hdr == (format == hdrFormat))
			{
				entry.used = true;
				std::swap(images.front(), entry);
				return images.front().image;
			}
		}
		constexpr int usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
		VkImageFormatProperties supported{};
		if (!ImageSupport(gpu, format, usage, supported) || !Fits(size, supported))
			return 0;
		std::unique_ptr<Graphics::Texture> image = std::make_unique<Texture>();
		image->extent = size;
		image->hdr = format == hdrFormat;
		Image& part = format == depthFormat ? image->depth : image->color;
		part.Create(size, format, usage);
		unsigned int next = Store(std::move(image));
		if (images.front().used || !images.back().used)
			std::swap(images.front(), images.back());
		Destroy(images.front().image);
		images.front() = {next, true};
		return next;
	}

	SceneInputs CopyOpaque(bool color, bool depth)
	{
		RequireOwner();
		SceneInputs result;
		Graphics::Texture* source = activeTarget;
		if (!Recording() || !source || !viewBound || source->depthOnly)
			return result;
		Graphics::InputCache& cache = inputCache[slot];
		const VkRect2D area = activeArea;
		if (color && source->copyColor)
		{
			result.color = PrepareSnapshot(cache.color, area.extent, source->hdr ? hdrFormat : shadedFormat);
		}
		if (depth && source->copyDepth)
		{
			result.depth = PrepareSnapshot(cache.depth, area.extent, depthFormat);
		}
		if (!result.color && !result.depth)
			return result;

		// Ending dynamic rendering resolves MSAA. Copy only this camera's viewport and
		// resume with LOAD, leaving the multisample attachments intact for transparency.
		const Handle parent = activeHandle;
		EndTarget();
		auto copy = [&](Image& from, Image& to)
		{
			from.Transition(commands, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			to.Transition(commands, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			VkImageCopy region{};
			region.srcSubresource = region.dstSubresource = {from.aspect, 0, 0, 1};
			region.srcOffset = {area.offset.x, area.offset.y, 0};
			region.extent = {area.extent.width, area.extent.height, 1};
			vkCmdCopyImage(commands, from.image, from.layout, to.image, to.layout, 1, &region);
			to.Transition(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		};
		if (result.color)
			copy(source->color, Find<Texture>(result.color)->color);
		if (result.depth)
			copy(source->depth, Find<Texture>(result.depth)->depth);
		if (result.color)
			TraceAttachments("opaqueColor", result.color, *Find<Texture>(result.color));
		if (result.depth)
			TraceAttachments("opaqueDepth", result.depth, *Find<Texture>(result.depth));
		flights[slot].graphicsTimes.Mark(commands, "opaqueCopy", parent);
		OpenTarget(parent, false, true);
		Viewport(area.offset.x, int(source->extent.height - area.extent.height) - area.offset.y, int(area.extent.width),
			int(area.extent.height), nullptr, false);
		return result;
	}

#if LIGHTSTEAM_HAS_POLYX
#include "Pipelines/Polyx/GraphicsProbe.inl"
#endif

	Handle BeginMotion(int outputWidth, int outputHeight)
	{
		if (!layerPass.parent || !activeTarget || !activeTarget->hdr || !activeTarget->canReadDepth)
			return 0;
		const VkExtent2D extent{uint32_t(outputWidth), uint32_t(outputHeight)};
		VkImageFormatProperties depth{};
		if (!Fits(extent, imageLimits->hdr) ||
			!ImageSupport(gpu, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, depth) ||
			!Fits(extent, depth))
			return 0;
		const VkExtent2D size = activeTarget->extent;
		BeginPrivate(motionPass, int(size.width), int(size.height), false);
		const float invalid[4]{};
		Viewport(0, 0, int(size.width), int(size.height), invalid, true);
		return activeHandle;
	}

	static void SavePoses(std::span<MotionStream*> streams)
	{
		if (streams.empty())
			return;
		// The stream for an earlier flight can be mapped or reused before this view finishes.
		// Preserve the final deformed vertices on the GPU, after this frame consumed the old poses.
		VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
		ready.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
		ready.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
		vkCmdPipelineBarrier(
			commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &ready, 0, nullptr, 0, nullptr);
		for (Graphics::MotionStream* stream : streams)
		{
			Graphics::Mesh* mesh = Find<Mesh>(stream->current);
			if (!mesh || !mesh->vertices || mesh->streamSlot == framesInFlight)
				continue;
			const VkDeviceSize bytes = VkDeviceSize(mesh->vertices) * sizeof(VertexData);
			Graphics::Mesh* history = Find<Mesh>(stream->previous);
			if (!history || history->capacity < bytes)
			{
				std::unique_ptr<Graphics::Mesh> next = std::make_unique<Mesh>();
				next->capacity = bytes;
				next->data.Create(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Device);
				Destroy(stream->previous);
				history = next.get();
				stream->previous = Store(std::move(next));
			}
			history->vertices = mesh->vertices;
			VkBufferCopy region{0, 0, bytes};
			vkCmdCopyBuffer(commands, mesh->data.buffer, history->data.buffer, 1, &region);
		}
		ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		ready.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
		vkCmdPipelineBarrier(
			commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &ready, 0, nullptr, 0, nullptr);
	}

	void EndMotion(std::span<MotionStream*> streams)
	{
		if (!motionPass.parent)
			return;
		Graphics::Texture* target = activeTarget;
		EndTarget();
		target->depth.Transition(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		try
		{
			SavePoses(streams);
		}
		catch (...)
		{
			ClosePrivate(motionPass);
			throw;
		}
		ClosePrivate(motionPass);
	}

	bool BeginInk()
	{
		if (!layerPass.parent || !activeTarget || !activeTarget->hdr || !activeTarget->canReadDepth)
			return false;
		const VkExtent2D extent = activeTarget->extent;
		BeginPrivate(inkPass, int(extent.width), int(extent.height), false);
		if (layerInk)
			return true;
		const float empty[] = {0, 0, 0, 0};
		Viewport(0, 0, int(extent.width), int(extent.height), empty, true);
		return true;
	}

	void EndInk()
	{
		layerInk = activeHandle;
		EndDepthPass(inkPass);
	}

	Handle ScreenTriangle()
	{
		if (!fullscreenTriangle)
		{
			const VertexData vertices[] = {{{-1, -1, 0}}, {{3, -1, 0}}, {{-1, 3, 0}}};
			fullscreenTriangle = CreateMesh(vertices, std::size(vertices), nullptr, 0);
		}
		return fullscreenTriangle;
	}

	bool SupportsHdrLayer(int width, int height)
	{
		return imageLimits && Fits({uint32_t(width), uint32_t(height)}, imageLimits->hdr);
	}

	int BeginLayer(int width, int height, int requested)
	{
		ScreenTriangle();
		layerInk = 0;
		BeginPrivate(layerPass, width, height, false, requested);
		return int(activeTarget->samples);
	}

	void AbortLayer()
	{
		if (layerPass.parent)
			ClosePrivate(layerPass);
		if (cleanPass.parent)
			ClosePrivate(cleanPass);
	}

	static Handle MeterExposure(Texture& source, ExposureHistory& history, float preExposure)
	{
		constexpr VkFormat format = VK_FORMAT_R32_SFLOAT;
		constexpr int usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
		bool previous = history.active;
		history.active = false;
		if (!computeQueue || !source.hdr)
			return 0;
		Graphics::Texture* meter = Find<Texture>(history.texture);
		if (!meter)
		{
			VkImageFormatProperties support{};
			if (!ImageSupport(gpu, format, usage, support))
				return 0;
			std::unique_ptr<Graphics::Texture> texture = std::make_unique<Texture>();
			texture->extent = {1, 1};
			texture->color.Create(texture->extent, format, usage);
			texture->sampler = nearestClamp;
			meter = texture.get();
			history.texture = Store(std::move(texture));
			previous = false;
		}
		if (!meteringPipeline)
		{
			std::unique_ptr<Graphics::StoragePipeline> pipeline = std::make_unique<StoragePipeline>();
			pipeline->Create(autoExposureSpirv, sizeof(autoExposureSpirv), "Meter", VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, true);
			meteringPipeline = std::move(pipeline);
		}
		Graphics::StoragePipeline& pipeline = *meteringPipeline;
		VkDescriptorSet set = Write(nullptr, 0).batch->Allocate(pipeline.set);
		VkDescriptorImageInfo image{nullptr, meter->color.view, VK_IMAGE_LAYOUT_GENERAL};
		VkDescriptorImageInfo scene{nullptr, source.color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
		VkWriteDescriptorSet writes[] = {
			{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &image},
			{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &scene}};
		vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);

		// Record after the HDR layer on the same queue. Never read back or wait for the GPU.
		struct Controls
		{
			VkExtent2D size;
			float response;
			// Sign carries the history flag so the common 16-byte push range remains valid.
			float sceneScale;
		} controls{source.extent, 1.f - std::exp(-history.delta * history.rate), (previous ? 1.f : -1.f) / preExposure};
		static_assert(sizeof(Controls) == 16);
		meter->color.Transition(commands, VK_IMAGE_LAYOUT_GENERAL);
		vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline.pipeline);
		vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline.layout, 0, 1, &set, 0, nullptr);
		vkCmdPushConstants(commands, pipeline.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(controls), &controls);
		vkCmdDispatch(commands, 1, 1, 1);
		meter->color.Transition(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		flights[slot].graphicsTimes.Mark(commands, "exposure", history.texture);
		history.active = true;
		return history.texture;
	}

	static Handle Bloom(Handle source, VkExtent2D size, float threshold)
	{
		Shader* shader = ShaderManager::Find(Shader::bloom);
		if (!shader)
			throw std::runtime_error("Missing built-in bloom shader");
		const Graphics::Handle program = shader->Handle();
		// Allocate before suspending the destination. Only the half-size image
		// and smaller levels are needed, since the upsampling blend runs in place.
		size_t levels = 0;
		do
		{
			size = {(size.width + 1) / 2, (size.height + 1) / 2};
			PrepareTarget(bloomPasses[levels], int(size.width), int(size.height), false, 1, true);
			++levels;
		} while (levels < bloomPasses.size() && size.width > 1 && size.height > 1);

		std::vector<uint8_t> bytes(sizeof(float) * 4);
		std::vector<TextureBinding> textures(1);
		textures[0].filteredClamp = true;
		auto filter = [&](size_t level, bool upsample)
		{
			const unsigned int target = bloomPasses[level].targets[slot];
			const VkExtent2D extent = Find<Texture>(source)->extent;
			float params[4] = {1.f / extent.width, 1.f / extent.height, threshold, .65f};
			memcpy(bytes.data(), params, sizeof(params));
			textures[0].texture = source;
			const Graphics::MaterialBinding material = BindMaterial(program, bytes, textures);
			OpenTarget(target, false, upsample);
			DrawOptions options;
			options.depthTest = false;
			options.state.cull = CullMode::Off;
			// A convex blend keeps brightness stable across different pyramid depths.
			if (upsample)
				options.state.blend = BlendMode::Alpha;
			Draw(fullscreenTriangle, program, options, material);
			EndTarget();
			source = target;
			threshold = -1;
		};

		const Handle parent = activeHandle;
		const VkRect2D area = activeArea;
		EndTarget();
		try
		{
			for (size_t i = 0; i < levels; ++i)
				filter(i, false);
			for (size_t i = levels - 1; i > 0; --i)
				filter(i - 1, true);
		}
		catch (...)
		{
			ResumeTarget(parent, area);
			throw;
		}
		ResumeTarget(parent, area);
		return source;
	}

	static Handle TemporalResolve(CameraFinish& finish, Handle color, Handle depth, VkExtent2D raster, int width, int height)
	{
		GpuTimer timer("temporal");
		Shader* shader = ShaderManager::Find(Shader::temporal);
		if (!shader)
			throw std::runtime_error("Missing temporal reconstruction shader");
		Graphics::Texture* last = Find<Texture>(finish.previous);
		bool valid = finish.historyValid && last && last->extent.width == width && last->extent.height == height;
		const float params[] = {float(raster.width), float(raster.height), finish.jitterX, finish.jitterY, float(width), float(height),
			float(valid), float(finish.orthographic), finish.preExposure / finish.previousScale, finish.preExposure, 0, 0};
		std::vector<uint8_t> bytes(sizeof params + sizeof finish.skyReprojection);
		memcpy(bytes.data(), params, sizeof params);
		memcpy(bytes.data() + sizeof params, finish.skyReprojection, sizeof finish.skyReprojection);
		std::vector<TextureBinding> textures;
		for (const Graphics::TextureField& field : shader->Program().textures)
		{
			if (field.name == "previousImage")
				textures.push_back({valid ? finish.previous : color, false, false, {}, true});
			else if (field.name == "previousDepth")
				textures.push_back({valid ? finish.previous : depth, true, true});
			else if (field.name == "sceneDepth")
				textures.push_back({depth, true, true});
			else if (field.name == "vectorDepth")
				textures.push_back({finish.vectors, true, true});
			else if (field.name == "vectors")
				textures.push_back({finish.vectors, true});
			else
				textures.push_back({color, false, false, {}, true});
		}
		const Graphics::Handle program = shader->Handle();
		Graphics::MaterialBinding material = BindMaterial(program, bytes, textures);
		TargetPass target;
		target.targets[slot] = finish.output;
		BeginPrivate(target, width, height, false);
		finish.output = target.targets[slot];
		Destroy(target.alternate[slot]);
		try
		{
			DrawOptions options;
			options.writeAlpha = true;
			options.state.cull = CullMode::Off;
			Draw(fullscreenTriangle, program, options, material);
		}
		catch (...)
		{
			ClosePrivate(target);
			throw;
		}
		EndDepthPass(target);
		return finish.output;
	}

	// Alternates two color targets. All passes see the same depth. Returns the last picture.
	static Handle DrawEffects(
		Handle color, Handle depth, VkExtent2D extent, std::span<const std::shared_ptr<Material>> effects, const ViewData* view)
	{
		for (const std::shared_ptr<Material>& effect : effects)
		{
			const MaterialDraw draw = effect->PrepareEffect(color, depth);
			if (!draw.program)
				continue;
			TargetPass& pass = color == effectPass.targets[slot] ? nextEffectPass : effectPass;
			BeginPrivate(pass, int(extent.width), int(extent.height), false);
			try
			{
				if (view)
					SetView(*view);
				else
					SetView({});
				DrawOptions options;
				options.depthTest = false;
				options.writeAlpha = true;
				options.state.cull = CullMode::Off;
				Draw(fullscreenTriangle, draw.program, options, draw.binding);
				color = activeHandle;
			}
			catch (...)
			{
				ClosePrivate(pass);
				throw;
			}
			ClosePrivate(pass);
		}
		return color;
	}

	void EndLayer(int x, int y, int width, int height, const float* crop, bool opaque, bool fxaa, const PostSettings& post,
		std::span<const std::shared_ptr<Material>> effects, const ViewData* view, ExposureHistory* metering, CameraFinish* finish,
		const FinalEffects& finalEffects)
	{
		TargetPass& open = cleanPass.parent ? cleanPass : layerPass;
		const Handle source = open.targets[slot];
		Graphics::Texture& layer = *activeTarget;
		VkExtent2D extent = layer.extent;
		const bool depth = layer.canReadDepth;
		EndTarget();
		if (depth)
			layer.depth.Transition(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		const float preExposure = finish ? finish->preExposure : 1;
		const Handle meter = metering ? MeterExposure(layer, *metering, preExposure) : 0;
		ClosePrivate(open);
		unsigned int color = source;
		unsigned int depthSource = source;
		// Store geometry history before screen-locked custom effects. Those effects
		// read the resolved camera's matching color and depth at presentation size.
		if (finish && finish->temporal && finish->vectors && depth)
		{
			color = TemporalResolve(*finish, color, source, extent, width, height);
			depthSource = color;
			extent = {uint32_t(width), uint32_t(height)};
		}
		color = DrawEffects(color, depth ? depthSource : 0, extent, effects, view);
		const Handle bloom = post.bloom > 0 ? Bloom(color, extent, post.bloomThreshold * preExposure) : 0;
		const float exposure = post.exposure - std::log2(preExposure);
		CameraFinish fallback;
		if (!finish)
			finish = &fallback;
		finish->focusActive = depth && post.depthOfField > 0;
		const Graphics::Texture* table = Find<Texture>(finish->lut.texture);
		finish->lutActive = table && table->extent.height >= 2 && table->extent.height <= 128 &&
			table->extent.width == table->extent.height * table->extent.height && post.lutStrength > 0;
		const bool filtered =
			fxaa || post.smoothScale || finish->focusActive || finish->vectors || post.lensDistortion != 0 || post.chromaticAberration > 0;
		Shader* shader = ShaderManager::Find(Shader::resolve);
		if (!shader)
			throw std::runtime_error("Missing built-in resolve shader");
		const std::array<float, 3>& ink = post.inkColor;
		const float4 tint = ShaderValues::ToLinear(float4(ink[0], ink[1], ink[2], 1));
		const bool displayFxaa = finish->displayFxaa && fxaa && (exposure != 0 || post.Enabled());
		// The depth-only fallback cannot distinguish object layers.
		const bool outline = depth && post.outlineMask != 0 && (post.outlineMask == -1 || layerInk);
		const float whole[] = {0, 0, 1, 1};
		const float* area = finish->reopen ? whole : crop;
		float params[32 + 16 * 4 + 28] = {area[0], area[1], area[2], area[3], exposure, float(post.toneMap), float(post.colorLevels),
			float(fxaa && !displayFxaa), 1.f / extent.width, 1.f / extent.height, float(extent.width), float(extent.height), post.bloom,
			post.bloomThreshold, post.saturation, post.contrast, post.vignette, outline ? post.outline : 0.f, meter ? 1.f : 0.f,
			layerInk ? (post.crease > 0 ? std::cos(post.crease * .01745329252f) : -1.f) : -2.f, tint.x, tint.y, tint.z,
			float(post.outlineWidth), float(post.palette.size()), post.dither, post.ditherOffset[0], post.ditherOffset[1], post.temperature,
			post.tint, (!opaque || writeCoverage) ? 1.f : 0.f, post.smoothScale ? 1.f : 0.f};
		for (size_t i = 0; i < post.palette.size() && i < 16; ++i)
		{
			const std::array<float, 3>& color = post.palette[i];
			const float4 linear = ShaderValues::ToLinear(float4(color[0], color[1], color[2], 1));
			memcpy(params + 32 + i * 4, linear.ptr(), sizeof(float) * 4);
		}
		const float camera[] = {post.lift[0], post.lift[1], post.lift[2], post.localExposure, 1.f / post.gamma[0], 1.f / post.gamma[1],
			1.f / post.gamma[2], finish->lutActive ? float(table->extent.height) : 0.f, post.gain[0], post.gain[1], post.gain[2],
			post.lutStrength, finish->nearClip, finish->farClip, float(finish->orthographic), post.focusDistance,
			depth ? post.depthOfField : 0.f, finish->vectors ? post.motionBlur : 0.f, post.lensDistortion, post.chromaticAberration, post.grain,
			float(FrameCount() % 256), finish->jitterX, finish->jitterY, crop[0], crop[1], crop[2], crop[3]};
		memcpy(params + 32 + 16 * 4, camera, sizeof camera);
		std::vector<uint8_t> bytes(sizeof(params));
		memcpy(bytes.data(), params, sizeof(params));
		const Graphics::Handle program = shader->Handle();
		std::vector<TextureBinding> textures;
		size_t sourceIndex = 0, depthIndex = 0;
		for (const Graphics::TextureField& field : shader->Program().textures)
		{
			if (field.name == "sceneDepth")
			{
				depthIndex = textures.size();
				textures.push_back({depth ? depthSource : 0, true, depth});
			}
			else if (field.name == "motionField")
				textures.push_back({finish->vectors, true});
			else if (field.name == "motionDepth")
				textures.push_back({finish->vectors, true, finish->vectors != 0});
			else if (field.name == "gradingTable")
				textures.push_back({finish->lutActive ? finish->lut.texture : 0, true, false, {}, true});
			else if (field.name == "inkMask")
				textures.push_back({layerInk, true});
			else if (field.name == "inkDepth")
				textures.push_back({layerInk, true, layerInk != 0});
			else if (field.name == "metering")
				textures.push_back({meter, true});
			else if (field.name == "bloomImage")
				textures.push_back({bloom, false, false, {}, true});
			else
			{
				sourceIndex = textures.size();
				textures.push_back({color, false, false, {}, filtered});
			}
		}
		Graphics::MaterialBinding material = BindMaterial(program, bytes, textures);
		if (displayFxaa)
		{
			// FXAA measures contrast in the displayed image. Reuse an existing full-screen
			// scratch target only when there is a preceding HDR or lens operation.
			GpuTimer timer("grade");
			Graphics::TargetPass& pass = color == effectPass.targets[slot] ? nextEffectPass : effectPass;
			BeginPrivate(pass, int(extent.width), int(extent.height), false);
			try
			{
				DrawOptions stage;
				stage.depthTest = false;
				stage.state.depthWrite = false;
				stage.state.cull = CullMode::Off;
				stage.writeAlpha = true;
				Draw(fullscreenTriangle, program, stage, material);
				textures[sourceIndex] = {activeHandle, false, false, {}, true};
			}
			catch (...)
			{
				ClosePrivate(pass);
				throw;
			}
			ClosePrivate(pass);
			params[7] = 2;
			memcpy(bytes.data(), params, sizeof(params));
			material = BindMaterial(program, bytes, textures);
		}
		DrawOptions options;
		options.depthTest = depth;
		options.state.depthWrite = depth;
		options.writeAlpha = true;
		options.state.cull = CullMode::Off;
		if (!finalEffects.materials.empty())
		{
			// Finish the picture at its final size first, so that these effects see what the player would see.
			const VkExtent2D size = finish->reopen ? layer.extent : VkExtent2D{uint32_t(width), uint32_t(height)};
			BeginPrivate(finalPass, int(size.width), int(size.height), false);
			const Handle finished = activeHandle;
			const bool finishedDepth = depth && activeTarget->canReadDepth;
			try
			{
				Draw(fullscreenTriangle, program, options, material);
			}
			catch (...)
			{
				ClosePrivate(finalPass);
				throw;
			}
			if (finishedDepth)
				EndDepthPass(finalPass);
			else
				ClosePrivate(finalPass);
			const Handle picture = DrawEffects(finished, finishedDepth ? finished : 0, size, finalEffects.materials, finalEffects.view);
			// Then only copy the result and its depth to where the picture belongs.
			std::ranges::fill(params, 0.f);
			params[2] = params[3] = 1;
			params[7] = 3;
			memcpy(bytes.data(), params, sizeof(params));
			textures[sourceIndex] = {picture};
			textures[depthIndex] = {finishedDepth ? finished : 0, true, finishedDepth};
			material = BindMaterial(program, bytes, textures);
		}
		if (finish->reopen)
		{
			layerInk = 0;
			BeginPrivate(cleanPass, int(layer.extent.width), int(layer.extent.height), false, layer.requestedSamples);
			const float empty[4]{};
			Viewport(0, 0, int(layer.extent.width), int(layer.extent.height), empty, true);
		}
		else
			Viewport(x, y, width, height, nullptr, !depth);
		options.state.blend = opaque || finish->reopen ? BlendMode::Opaque : BlendMode::Premultiplied;
		Draw(fullscreenTriangle, program, options, material);
	}

	static VkDescriptorBufferInfo ClusterLights(Batch& batch, const ViewData& view, const std::vector<uint32_t>& data, bool direct)
	{
		if (data.empty() || !view.grid[0])
			return {};
		const uint32_t columns = uint32_t(view.grid[0]), rows = uint32_t(view.grid[1]);
		const VkPhysicalDeviceLimits& limits = properties.limits;
		if (!columns || !rows || columns > 16384 || rows > 16384 || data.size() % 20)
			throw std::invalid_argument("Invalid light grid");
		const VkDeviceSize cells = VkDeviceSize(columns) * rows * 16;
		const uint32_t lightCount = uint32_t(data.size() / 20);
		const VkDeviceSize prefix = cells * 8 + lightCount * 84ull;
		const VkDeviceSize budget = std::min<VkDeviceSize>(limits.maxStorageBufferRange, 32 * 1024 * 1024);
		if (prefix > budget)
			throw std::runtime_error("Light grid exceeds storage budget for this view");
		uint32_t capacity = uint32_t(std::min<VkDeviceSize>(lightCount, (budget - prefix) / (4 * cells)));
		if (direct)
			capacity = 0;
		const VkDeviceSize bytes = prefix + capacity * 4 * cells;
		if (trace::enabled)
			fprintf(stderr, "RENDER1 lights=%u cells=%llu capacity=%u direct=%d bytes=%llu\n", lightCount, (unsigned long long)cells, capacity,
				direct, (unsigned long long)bytes);
		if (!direct && !clusterPipeline)
		{
			std::unique_ptr<Graphics::StoragePipeline> pipeline = std::make_unique<StoragePipeline>();
			pipeline->Create(lightClustersSpirv, sizeof(lightClustersSpirv), "Cluster");
			clusterPipeline = std::move(pipeline);
		}
		std::vector<Graphics::ClusterBuffer>& buffers = clusterBuffers[slot];
		if (clusterIndex == buffers.size())
			buffers.emplace_back();
		// ResetDraws runs only after the flight fence. Each camera keeps a separate immutable binding.
		Graphics::ClusterBuffer& allocation = buffers[clusterIndex++];
		if (allocation.capacity < bytes)
		{
			std::unique_ptr<Graphics::Buffer> fresh = std::make_unique<Buffer>();
			fresh->Create(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Device);
			allocation.data = std::move(fresh);
			allocation.capacity = bytes;
		}
		VkDescriptorBufferInfo buffer{allocation.data->buffer, 0, bytes};
		VkDescriptorSet set{};
		if (!direct)
		{
			set = batch.Allocate(clusterPipeline->set);
			VkWriteDescriptorSet update{
				VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &buffer, nullptr};
			vkUpdateDescriptorSets(device, 1, &update, 0, nullptr);
		}
		Upload([&](VkCommandBuffer cmd)
		{
			for (size_t i = 0; i < data.size(); i += 16384)
			{
				const size_t count = std::min<size_t>(16384, data.size() - i);
				vkCmdUpdateBuffer(cmd, buffer.buffer, cells * 8 + i * 4, count * 4, data.data() + i);
			}
			VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
			barrier.buffer = buffer.buffer;
			barrier.size = bytes;
			barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			if (direct)
			{
				// One tile, all slices sharing the same list. No compute support is required.
				const uint32_t all = 128 + lightCount * 80;
				uint32_t headers[32];
				for (int i = 0; i < 16; ++i)
				{
					headers[i * 2] = all;
					headers[i * 2 + 1] = lightCount;
				}
				vkCmdUpdateBuffer(cmd, buffer.buffer, 0, sizeof(headers), headers);
				std::vector<uint32_t> list(lightCount);
				for (uint32_t i = 0; i < lightCount; ++i)
					list[i] = 128 + i * 80 + 16;
				for (size_t i = 0; i < list.size(); i += 16384)
				{
					uint64_t n = std::min<size_t>(16384, list.size() - i);
					vkCmdUpdateBuffer(cmd, buffer.buffer, all + i * 4, n * 4, list.data() + i);
				}
				barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
				vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
					VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 1, &barrier, 0, nullptr);
				return;
			}
			barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
			vkCmdPipelineBarrier(
				cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 1, &barrier, 0, nullptr);
			VkPipelineLayout layout = clusterPipeline->layout;
			uint32_t constants[]{columns, rows, lightCount, capacity};
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, clusterPipeline->pipeline);
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
			vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants), constants);
			vkCmdDispatch(cmd, (columns + 7) / 8, (rows + 7) / 8, 16);
			barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
			vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
				VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 1, &barrier, 0, nullptr);
		});
		return buffer;
	}

	void SetView(const ViewData& source, const std::vector<uint32_t>& clusters, TextureBinding environment, const ReflectionMaps& reflections,
		SceneInputs inputs, bool reuseClusters)
	{
		RequireOwner();
		if (!Recording() || !activeTarget)
			return;
		trace::Timer timer{trace::counts.descriptorsNs};
		Graphics::ViewData view = source;
		view.raster[0] = float(activeArea.offset.x);
		view.raster[1] = float(activeArea.offset.y);
		view.raster[2] = float(activeArea.extent.width);
		view.raster[3] = float(activeArea.extent.height);
		if (clusters.empty())
			view.grid[0] = 0;
		const uint64_t cellBytes = uint64_t(view.grid[0]) * uint64_t(view.grid[1]) * 16 * 8;
		const uint64_t gridBudget = std::min<uint64_t>(properties.limits.maxStorageBufferRange, 32 * 1024 * 1024);
		const bool direct = view.grid[0] && (!computeQueue || cellBytes + clusters.size() / 20 * 84 > gridBudget);
		const bool resumed = reuseClusters || inputs.color || inputs.depth;
		if (resumed ? opaqueDirect : direct)
			view.grid[0] = view.grid[1] = 1;
		auto sampleView = [](TextureBinding binding) -> VkImageView
		{
			if (!binding.texture)
				return nullptr;
			Graphics::Texture* texture = Find<Texture>(binding.texture);
			if (!texture)
				return nullptr;
			return binding.linear || texture->hdr ? texture->color.view : texture->color.shaded;
		};
		const VkImageView sky = sampleView(environment);
		if (!sky)
			view.environment[2] = view.environment[3] = 0;
		VkImageView local[2]{};
		for (int i = 0; i < 2; ++i)
		{
			local[i] = sampleView(reflections[i]);
			if (!local[i])
				view.probeCenter[i][3] = 0;
		}
		Graphics::Texture* color = Find<Texture>(inputs.color);
		Graphics::Texture* depth = Find<Texture>(inputs.depth);
		Graphics::Texture* coverage = Find<Texture>(inputs.occlusion);
		if (!coverage)
		{
			view.occlusion[0] = 0;
			view.detail[1] = 0;
		}
		Graphics::Texture* ranges = Find<Texture>(inputs.hierarchy);
		if (!ranges)
			view.detail[3] = 0;
		if (!inputs.rays)
			std::fill_n(view.raySettings, 4, 0.f);
		if (activeHandle == occlusionPass.targets[slot] && activeTarget && !activeTarget->depthOnly)
			view.raySettings[3] = -1;
		view.sceneInputs[0] = color ? 1.f : 0.f;
		view.sceneInputs[1] = depth ? 1.f : 0.f;
		view.sceneInputs[2] = coverage && coverage->colorOnly ? 1.f : 0.f;
		VkImageView visibility = nullptr;
		if (coverage)
			visibility = coverage->colorOnly ? coverage->color.view : coverage->depth.view;
		Graphics::Slice slice = Write(&view, sizeof(view));
		if (!resumed)
		{
			opaqueGrid = ClusterLights(*slice.batch, view, clusters, direct);
			opaqueDirect = direct;
		}
		const VkDescriptorBufferInfo& storage = opaqueGrid;
		Graphics::Texture* shadow = view.shadow[0] > 0 ? Find<Texture>(shadowPass.targets[slot]) : nullptr;
		VkDescriptorSet set = slice.batch->CameraSet(storage.buffer, storage.range, shadow ? shadow->depth.view : nullptr, sky, local,
			color ? color->color.view : nullptr, depth ? depth->depth.view : nullptr, visibility, ranges ? ranges->color.view : nullptr,
			RayBuffer(inputs.rays));
		vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, Layouts().view, 0, 1, &set, 1, &slice.offset);
		extendedLighting = inputs.rays || view.lightCount[3] || view.giGrid[3] > 0 || view.worldSky[0] > 0 || view.worldSky[1] > 0 ||
			view.worldFog[0] > 0 || view.worldFog[2] > 0 || view.localFog[0].centerDensity[3] > 0;
		for (float detail : view.detail)
		{
			if (detail > 0)
				extendedLighting = true;
		}
		for (const float (&plane)[4] : view.probePlane)
		{
			if (plane[0] || plane[1] || plane[2] || plane[3])
				extendedLighting = true;
		}
		viewBound = true;
	}

	MaterialBinding BindMaterial(Handle program, const std::vector<uint8_t>& data, const std::vector<TextureBinding>& textures)
	{
		RequireOwner();
		Graphics::Pipeline* p = Find<Pipeline>(program);
		if (!Recording() || !p)
			return {};
		trace::Timer timer{trace::counts.descriptorsNs};
		if (data.size() != p->bytes || data.size() > Batch::capacity)
			throw std::runtime_error("Material layout mismatch");
		MaterialBinding binding;
		binding.frame = current.serial;
		binding.program = program;
		if (!p->HasMaterial())
			return binding;
		Graphics::Slice slice = Write(data.data(), p->bytes);
		binding.offset = slice.offset;
		binding.set = reinterpret_cast<uint64_t>(MaterialSet(*slice.batch, *p, textures));
		return binding;
	}

	bool IsBound(const MaterialBinding& binding)
	{
		return Recording() && binding.program && binding.frame == current.serial;
	}

	void Draw(Handle mesh, Handle program, const DrawOptions& options, const MaterialBinding& material, const ObjectData* object,
		const InstanceData* instances)
	{
		RecordDraw(mesh, program, options, material, object, instances, VK_NULL_HANDLE);
	}

	static void RecordDraw(Handle mesh, Handle program, const DrawOptions& options, const MaterialBinding& material, const ObjectData* object,
		const InstanceData* instances, [[maybe_unused]] VkDescriptorSet raySet)
	{
		RequireOwner();
		if (!Recording())
			return;
		Graphics::Mesh* m = Find<Mesh>(mesh);
		if (m && m->data.mapped && m->streamSlot != current.slot)
		{
			throw std::logic_error("Cannot borrow another flight's streaming mesh");
		}
		Graphics::Pipeline* p = Find<Pipeline>(program);
		if (!activeTarget || !m || !p)
			return;
#if LIGHTSTEAM_HAS_RAYS
		if (p->raySurface != (raySet != VK_NULL_HANDLE))
			throw std::logic_error("Invalid ray stream binding");
#endif
		if (!IsBound(material) || material.program != program)
			throw std::logic_error("Material belongs to another frame or program");
		if (p->usesView && !viewBound)
			throw std::logic_error("Set the view before drawing");
		if (p->instanced != (instances != nullptr) || !options.instances || (instances && options.instances > maxInstances))
			throw std::logic_error("Invalid instance data for program");
		if (p->usesObject && !p->instanced && !object)
			throw std::logic_error("Program requires an object transform");
		activeTarget->blank = false;
		++counts.calls;
		const uint64_t triangles = uint64_t((m->indices ? m->indices : m->vertices) / 3) * options.instances;
		if (!options.lines)
			counts.triangles += triangles;
		Graphics::DrawOptions state = options;
		if (writeCoverage || layerPass.parent)
			state.writeAlpha = true;
#if LIGHTSTEAM_HAS_POLYX
		if (probePass.parent)
			state.writeAlpha = true;
#endif
		VkPipeline pipeline = p->Get(state, activeTarget->hdr, activeHandle == shadowPass.targets[slot], mesh == fullscreenTriangle,
			activeTarget->samples, activeTarget->depthOnly, activeTarget->colorOnly, viewBound && extendedLighting);
		if (trace::enabled)
		{
			RenderTrace::Counters& c = trace::counts;
			++c.draws;
			if (!options.lines)
				c.triangles += unsigned(triangles);
			if (boundMesh != m->data.buffer)
				++c.meshBinds;
			if (boundPipeline != pipeline)
				++c.pipelineBinds;
		}
		if (boundPipeline != pipeline)
		{
			vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			boundPipeline = pipeline;
			// Binding an object set with a different layout can invalidate the material set.
			if (boundMaterial.program != program)
				boundMaterial = {};
		}
		if (p->HasMaterial() &&
			(boundMaterial.program != program || boundMaterial.set != material.set || boundMaterial.offset != material.offset))
		{
			VkDescriptorSet set = reinterpret_cast<VkDescriptorSet>(material.set);
			vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, p->layout, 1, 1, &set, p->bytes ? 1 : 0, &material.offset);
			boundMaterial = material;
		}
		if (p->usesObject)
		{
			trace::Timer timer{trace::counts.descriptorsNs};
			constexpr uint32_t fullRange = sizeof(InstanceData) * maxInstances;
			Graphics::Slice slice =
				instances ? Write(instances, options.instances * uint32_t(sizeof(InstanceData)), fullRange) : Write(object, sizeof(*object));
			VkDescriptorSet set = instances ? slice.batch->Block(slice.batch->instances, fullRange, options.lightmap)
											: slice.batch->Block(slice.batch->object, sizeof(*object), options.lightmap);
			vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, p->layout, 2, 1, &set, 1, &slice.offset);
		}
		if (boundMesh != m->data.buffer)
		{
			boundMesh = m->data.buffer;
			VkDeviceSize offset = 0;
			vkCmdBindVertexBuffers(commands, 0, 1, &boundMesh, &offset);
			if (m->indices)
				vkCmdBindIndexBuffer(commands, boundMesh, m->indexOffset, VK_INDEX_TYPE_UINT32);
		}
		if (p->inputs[6] != unused)
		{
			const Graphics::Mesh* history = Find<Mesh>(options.previousGeometry);
			VkBuffer buffer = history && history->vertices == m->vertices ? history->data.buffer : boundMesh;
			VkDeviceSize offset = 0;
			vkCmdBindVertexBuffers(commands, 1, 1, &buffer, &offset);
		}
#if LIGHTSTEAM_HAS_RAYS
		if (raySet)
		{
			vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, p->layout, 3, 1, &raySet, 0, nullptr);
			vkCmdDraw(commands, m->vertices, 1, 0, 0);
			return;
		}
#endif
		if (m->indices)
		{
			vkCmdDrawIndexed(commands, m->indices, options.instances, 0, 0, 0);
		}
		else
			vkCmdDraw(commands, m->vertices, options.instances, 0, 0);
	}

	static void CreateUiPool()
	{
		uiTextureLimit = 4096;
		uiTextureCount = 0;
		// Leave room for backend-managed font textures even at the engine registration limit.
		VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, uiTextureLimit + IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE},
			{VK_DESCRIPTOR_TYPE_SAMPLER, IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE}};
		VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
		ci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
		ci.maxSets = sizes[0].descriptorCount + sizes[1].descriptorCount;
		ci.poolSizeCount = 2;
		ci.pPoolSizes = sizes;
		VkDescriptorPool pool{};
		Check(vkCreateDescriptorPool(device, &ci, nullptr, &pool), "vkCreateDescriptorPool(UI)");
		uiPool = pool;
	}

	static void ReleaseUI()
	{
		if (ImGui::GetIO().BackendRendererUserData)
			ImGui_ImplVulkan_Shutdown();
		if (panelPass)
			vkDestroyRenderPass(device, panelPass, nullptr);
		panelPass = nullptr;
		vkDestroyDescriptorPool(device, uiPool, nullptr);
		uiPool = nullptr;
		if (window)
			ImGui_ImplSDL3_Shutdown();
	}

	void InitUI()
	{
		if (window)
		{
			if (!swap.Swapchain && !Rebuild())
				throw std::runtime_error("No drawable window");
			if (!ImGui_ImplSDL3_InitForVulkan(window))
				throw std::runtime_error(SDL_GetError());
		}
		ImGui_ImplVulkan_InitInfo info{};
		info.ApiVersion = VK_API_VERSION_1_3;
		info.Instance = instance;
		info.PhysicalDevice = gpu;
		info.Device = device;
		info.PipelineCache = pipelineCache.Handle();
		info.QueueFamily = family;
		info.Queue = queue;
		info.MinImageCount = 2;
		info.ImageCount = window ? swap.ImageCount : framesInFlight;
		info.CheckVkResultFn = [](VkResult r)
		{
			if (r < 0)
				Check(r, "ImGui Vulkan backend");
		};
		try
		{
			CreateUiPool();
			info.DescriptorPool = uiPool;
			info.PipelineInfoMain.RenderPass = window ? swap.RenderPass : PanelPass(colorFormat);
			if (!ImGui_ImplVulkan_Init(&info))
				throw std::runtime_error("Vulkan UI initialization failed");
			if (window)
				Presentation::InstallViewportCallbacks();
		}
		catch (...)
		{
			ReleaseUI();
			throw;
		}
		++uiGeneration;
		uiReady = true;
	}

	void ShutdownUI()
	{
		if (!uiReady)
			return;
		vkDeviceWaitIdle(device);
		uiReady = false;
		ReleaseUI();
	}

	void Shutdown()
	{
		ShutdownUI();
		const bool idle = device && vkDeviceWaitIdle(device) == VK_SUCCESS;
		if (idle)
		{
			for (Graphics::Flight& f : flights)
			{
				if (f.pending)
				{
					f.graphicsTimes.Collect();
					f.uploadTimes.Collect();
				}
			}
		}
		MemorySnapshot("idle");
		transferTimes.Release();
		gpuTimes.clear();
		requestTimings = false;
		for (Graphics::Flight& f : flights)
		{
			f.graphicsTimes.Release();
			f.uploadTimes.Release();
		}
		Presentation::Destroy(swap);
		for (Graphics::Flight& f : flights)
		{
			Presentation::ReleaseSlot(f.frame, f.acquire);
		}
		for (Graphics::Flight& f : flights)
		{
			f = {};
		}
		uploads = commands = nullptr;
		slot = nextSlot = 0;
		activeTarget = nullptr;
		boundPipeline = nullptr;
		boundMesh = nullptr;
		boundMaterial = {};
		viewBound = false;
		current = {};
		swap.AttachmentDesc.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
		dirty = true;
		resources.clear();
		layerPass = {};
		cleanPass = {};
		effectPass = {};
		nextEffectPass = {};
		finalPass = {};
		shadowPass = {};
		pickPass = {};
		inkPass = {};
		motionPass = {};
		opaqueGrid = {};
		opaqueDirect = false;
		occlusionPass = {};
		ambientPass = {};
		depthRangePass = {};
		coarseDepthPass = {};
		reflectionPass = {};
		bloomPasses = {};
		inputCache = {};
		layerInk = 0;
#if LIGHTSTEAM_HAS_POLYX
		probePass = {};
		eyePass = {};
#endif
		writeCoverage = false;
		fullscreenTriangle = 0;
		retiring.clear();
		skinJobs.clear();
		skinPipeline.reset();
		clusterPipeline.reset();
		meteringPipeline.reset();
#if LIGHTSTEAM_HAS_RAYS
		rayFilterPipeline.reset();
		rayPipeline.reset();
		rayQueries = false;
#endif
		for (std::vector<Graphics::ClusterBuffer>& buffers : clusterBuffers)
			buffers.clear();
		if (uploadPool)
			vkDestroyCommandPool(device, uploadPool, nullptr);
		uploadPool = nullptr;
		for (std::vector<std::unique_ptr<Graphics::Batch>>& list : frameBatches)
		{
			list.clear();
		}
		sharedLayouts.reset();
		for (VkSampler(&wrapU)[3][9] : materialSamplers)
		{
			for (VkSampler(&wrapV)[9] : wrapU)
			{
				for (VkSampler& sampler : wrapV)
				{
					if (sampler)
						vkDestroySampler(device, sampler, nullptr);
					sampler = nullptr;
				}
			}
		}
		if (nearestSampler)
			vkDestroySampler(device, nearestSampler, nullptr);
		if (linearSampler)
			vkDestroySampler(device, linearSampler, nullptr);
		if (panoramaSampler)
			vkDestroySampler(device, panoramaSampler, nullptr);
		if (nearestClamp)
			vkDestroySampler(device, nearestClamp, nullptr);
		if (linearClamp)
			vkDestroySampler(device, linearClamp, nullptr);
		nearestSampler = linearSampler = nearestClamp = linearClamp = panoramaSampler = nullptr;
		white = 0;
		MemorySnapshot("released");
		if (allocator)
			vmaDestroyAllocator(allocator);
		pipelineCache.Close(device, idle && errors.load() == 0);
		if (device)
			vkDestroyDevice(device, nullptr);
		if (swap.Surface)
			SDL_Vulkan_DestroySurface(instance, swap.Surface, nullptr);
		if (messenger)
		{
			PFN_vkDestroyDebugUtilsMessengerEXT release =
				reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
			release(instance, messenger, nullptr);
		}
		if (instance)
			vkDestroyInstance(instance, nullptr);
		swap.Surface = nullptr;
		window = nullptr;
		allocator = nullptr;
		imageLimits.reset();
		device = nullptr;
		gpu = nullptr;
		queue = nullptr;
		instance = nullptr;
		messenger = nullptr;
		vsync = true;
	}
}

bool Presentation::ResizeSecondary(Window& w, int width, int height)
{
	using namespace Graphics;
	if (width <= 0 || height <= 0)
		return false;
	VkBool32 supported{};
	Check(vkGetPhysicalDeviceSurfaceSupportKHR(gpu, family, w.Surface, &supported), "vkGetPhysicalDeviceSurfaceSupportKHR(secondary)");
	if (!supported)
		throw std::runtime_error("Detached surface cannot present on the graphics queue");
	SurfaceChoice choice;
	if (const char* reason = InspectSurface(gpu, *imageLimits, {uint32_t(width), uint32_t(height)}, false, choice, w.Surface))
	{
		throw std::runtime_error(reason);
	}
	if (!choice.extent.width || !choice.extent.height)
		return false;
	if (choice.format.format != swap.SurfaceFormat.format)
	{
		throw std::runtime_error("Detached surface format is incompatible with the UI pipeline");
	}
	BuildSurface(w, choice, true);
	return true;
}

namespace Graphics
{
	bool Frame::Recording() const
	{
		return status == FrameStatus::Ready;
	}
}
