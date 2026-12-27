#include "Graphics.h"
#include "Animation.h"
#include "SkinningGPU.h"
#include "SkinningSpirv.h"
#include "GraphicsTest.h"
#include "Presentation.h"
#include "RenderTrace.h"
#include <vulkan/vulkan.h>
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_vulkan.h"
#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

namespace Graphics
{
	namespace
	{
		namespace trace = RenderTrace;
		Test::Fault fault{};
		bool Consume(Test::Fault point)
		{
			if (fault != point) return false;
			fault = Test::Fault::None;
			return true;
		}
		void Check(VkResult result, const char* operation)
		{
			if (result != VK_SUCCESS)
			{
				throw std::runtime_error(std::string(operation) + " failed with VkResult " + std::to_string(result) + " (session " + std::to_string(trace::session) + ", attempt " + std::to_string(trace::attempt) + ")");
			}
		}

		void FailCreation(Test::Fault point, const char* operation)
		{
			if (Consume(point)) Check(VK_ERROR_OUT_OF_HOST_MEMORY, operation);
		}

		std::atomic<int> errors{};
		bool validationActive;
		Frame current;
		uint64_t serial;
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
		VKAPI_ATTR VkBool32 VKAPI_CALL Report(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
			VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT* data, void*)
		{
			if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ++errors;
			if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT ||
				(type & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT) ||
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
		VkQueue queue;
		uint32_t family;
		bool computeQueue = false;
		uint64_t skinDispatches = 0;
		void DispatchSkins(VkCommandBuffer cmd);
		VmaAllocator allocator;
		VkSampler nearestSampler, linearSampler, nearestClamp, linearClamp;
		uint64_t uiGeneration;
		VkDescriptorPool uiPool{};
		uint32_t uiTextureCount{}, uiTextureLimit{};
		ImGui_ImplVulkanH_Window swap;
		bool playerOutput, maintenance;
		bool HasExtension(const std::vector<VkExtensionProperties>& list, const char* name)
		{
			return std::any_of(list.begin(), list.end(), [&](auto& e) { return !strcmp(e.extensionName, name); });
		}
		void BlitGame(Handle target);

		// Images hold sRGB bytes. The second view converts to linear light for shading and blending.
		constexpr VkFormat colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
		constexpr VkFormat shadedFormat = VK_FORMAT_R8G8B8A8_SRGB;
		constexpr VkFormat colorViews[] = {colorFormat, shadedFormat};
		constexpr VkFormat depthFormat = VK_FORMAT_D32_SFLOAT;
		constexpr VkImageUsageFlags sampledUsage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
			VK_IMAGE_USAGE_SAMPLED_BIT;
		constexpr VkImageUsageFlags targetUsage = sampledUsage | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

		struct ImageLimits
		{
			VkImageFormatProperties sampled{}, target{}, depth{};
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

		bool ImageSupport(VkPhysicalDevice candidate, VkFormat format, VkImageUsageFlags usage, VkImageFormatProperties& limits, VkImageCreateFlags flags = 0)
		{
			auto result = vkGetPhysicalDeviceImageFormatProperties(candidate, format, VK_IMAGE_TYPE_2D,
				VK_IMAGE_TILING_OPTIMAL, usage, flags, &limits);
			if (result == VK_ERROR_FORMAT_NOT_SUPPORTED) return false;
			Check(result, "vkGetPhysicalDeviceImageFormatProperties");
			return (limits.sampleCounts & VK_SAMPLE_COUNT_1_BIT) != 0;
		}

		const char* InspectImages(VkPhysicalDevice candidate, const VkPhysicalDeviceLimits& limits, ImageLimits& out)
		{
			if (limits.maxSamplerAllocationCount < 4 + IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE ||
				fault == Test::Fault::LowSamplers) return "insufficient engine and UI sampler capacity";
			VkFormatProperties format{}, shaded{};
			vkGetPhysicalDeviceFormatProperties(candidate, colorFormat, &format);
			vkGetPhysicalDeviceFormatProperties(candidate, shadedFormat, &shaded);
			const VkFormatFeatureFlags flags = VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
				VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | (playerOutput ? VK_FORMAT_FEATURE_BLIT_SRC_BIT : 0);
			if (fault == Test::Fault::NoFilter || (format.optimalTilingFeatures & shaded.optimalTilingFeatures & flags) != flags ||
				!ImageSupport(candidate, colorFormat, sampledUsage, out.sampled, VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT) ||
				!ImageSupport(candidate, colorFormat, targetUsage, out.target, VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT)) return "RGBA8 sampling, target or blit support";
			if (fault == Test::Fault::NoDepth ||
				!ImageSupport(candidate, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, out.depth))
			{
				return "D32_SFLOAT depth attachment unsupported";
			}
			auto bound = uint32_t(limits.viewportBoundsRange[1]);
			out.framebuffer = {
				std::min({limits.maxFramebufferWidth, limits.maxViewportDimensions[0], limits.maxImageDimension2D, bound}),
				std::min({limits.maxFramebufferHeight, limits.maxViewportDimensions[1], limits.maxImageDimension2D, bound})};
			if (fault == Test::Fault::SmallViewport) out.framebuffer = {1, 1};
			return nullptr;
		}

		template<class T, class Query>
		std::vector<T> Enumerate(const char* operation, Query query)
		{
			for (int attempt = 0; attempt < 4; ++attempt)
			{
				uint32_t count = 0;
				auto result = query(&count, nullptr);
				if (result == VK_INCOMPLETE) continue;
				Check(result, operation);
				if (!count) return {};
				if (count > 65536) throw std::runtime_error(std::string(operation) + " count exceeds supported limit");
				std::vector<T> values(count);
				result = query(&count, values.data());
				if (result == VK_INCOMPLETE) continue;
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

		const char* InspectSurface(VkPhysicalDevice candidate, const ImageLimits& limits, VkExtent2D requested,
			bool sync, SurfaceChoice& choice, VkSurfaceKHR surface = swap.Surface)
		{
			auto& caps = choice.caps;
			Check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(candidate, surface, &caps),
				"vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
			if (fault == Test::Fault::NoUsage) caps.supportedUsageFlags = 0;
			if (fault == Test::Fault::NoAlpha) caps.supportedCompositeAlpha = 0;
			if (fault == Test::Fault::OneImage) caps.maxImageCount = 1;
			VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
			if (playerOutput) usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
			if ((caps.supportedUsageFlags & usage) != usage) return "surface image usage unsupported";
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
			if (visible && !Fits(choice.extent, limits.framebuffer)) return "surface exceeds framebuffer or viewport limits";
			if (visible && playerOutput && (!Fits(choice.extent, limits.target) || !Fits(choice.extent, limits.depth)))
			{
				return "surface exceeds game target or depth limits";
			}

			auto modes = Enumerate<VkPresentModeKHR>("vkGetPhysicalDeviceSurfacePresentModesKHR",
				[&](auto count, auto data) { return vkGetPhysicalDeviceSurfacePresentModesKHR(candidate, surface, count, data); });
			auto supports = [&](VkPresentModeKHR mode) { return std::find(modes.begin(), modes.end(), mode) != modes.end(); };
			if (!supports(VK_PRESENT_MODE_FIFO_KHR)) return "surface missing FIFO present mode";
			if (!sync)
			{
				auto first = playerOutput ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_MAILBOX_KHR;
				auto second = playerOutput ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_IMMEDIATE_KHR;
				if (supports(first)) choice.mode = first;
				else if (supports(second)) choice.mode = second;
			}
			const bool spare = choice.mode == VK_PRESENT_MODE_FIFO_KHR ||
				(playerOutput && choice.mode == VK_PRESENT_MODE_MAILBOX_KHR);
			choice.count = std::max(caps.minImageCount, framesInFlight + (spare ? 1u : 0u));
			if (caps.maxImageCount) choice.count = std::min(choice.count, caps.maxImageCount);
			if (choice.count < framesInFlight) return "surface requires fewer than two images";

			auto formats = Enumerate<VkSurfaceFormatKHR>("vkGetPhysicalDeviceSurfaceFormatsKHR",
				[&](auto count, auto data) { return vkGetPhysicalDeviceSurfaceFormatsKHR(candidate, surface, count, data); });
			if (formats.empty() || fault == Test::Fault::NoFormats) return "empty surface format list";
			for (auto wanted : {VK_FORMAT_B8G8R8A8_UNORM, colorFormat, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB})
			{
				for (auto pair : formats)
				{
					if (pair.format != wanted || pair.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) continue;
					VkFormatProperties info{};
					vkGetPhysicalDeviceFormatProperties(candidate, wanted, &info);
					if (!(info.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)) continue;
					if (playerOutput && (!(info.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) || fault == Test::Fault::NoBlit)) continue;
					VkImageFormatProperties image{};
					if (!ImageSupport(candidate, wanted, usage, image) || (visible && !Fits(choice.extent, image))) continue;
					choice.format = pair;
					return nullptr;
				}
			}
			return playerOutput ? "no compatible surface for player blit" : "no compatible UI surface format";
		}

		void ChooseDevice()
		{
			auto devices = Enumerate<VkPhysicalDevice>("vkEnumeratePhysicalDevices",
				[&](auto count, auto data) { return vkEnumeratePhysicalDevices(instance, count, data); });
			int w = 0, h = 0;
			if (!SDL_GetWindowSizeInPixels(window, &w, &h)) throw std::runtime_error(SDL_GetError());
			std::string rejected;
			int best = -1;
			for (auto candidate : devices)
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
				if (fault == Test::Fault::OldApi || info.apiVersion < VK_API_VERSION_1_3)
				{
					reject("Vulkan 1.3 required");
					continue;
				}
				VkPhysicalDeviceVulkan13Features features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
				VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features};
				vkGetPhysicalDeviceFeatures2(candidate, &caps);
				if (!features.dynamicRendering || fault == Test::Fault::NoDynamic)
				{
					reject("dynamic rendering unavailable");
					continue;
				}
				auto extensions = Enumerate<VkExtensionProperties>("vkEnumerateDeviceExtensionProperties",
					[&](auto count, auto data) { return vkEnumerateDeviceExtensionProperties(candidate, nullptr, count, data); });
				if (std::none_of(extensions.begin(), extensions.end(), [](const auto& e)
					{
						return !strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
					}))
				{
					reject("VK_KHR_swapchain unavailable");
					continue;
				}
				uint32_t n = 0;
				vkGetPhysicalDeviceQueueFamilyProperties(candidate, &n, nullptr);
				std::vector<VkQueueFamilyProperties> families(n);
				vkGetPhysicalDeviceQueueFamilyProperties(candidate, &n, families.data());
				uint32_t i = 0;
				for (; i < n; ++i)
				{
					if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !families[i].queueCount) continue;
					VkBool32 present = false;
					Check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, swap.Surface, &present), "vkGetPhysicalDeviceSurfaceSupportKHR");
					if (present && fault != Test::Fault::NoPresent) break;
				}
				if (i == n)
				{
					reject("no graphics queue with presentation support");
					continue;
				}
				ImageLimits images;
				SurfaceChoice surface;
				if (auto reason = InspectImages(candidate, info.limits, images))
				{
					reject(reason);
					continue;
				}
				if (auto reason = InspectSurface(candidate, images, {uint32_t(w), uint32_t(h)}, true, surface))
				{
					reject(reason);
					continue;
				}
				int score = info.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 1;
				if (score <= best) continue;
				best = score;
				gpu = candidate;
				properties = info;
				imageLimits = std::make_unique<const ImageLimits>(images);
				family = i;
				computeQueue = (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
				timestampBits = families[i].timestampValidBits;
			}
			if (best < 0) throw std::runtime_error("No compatible Vulkan graphics device" + rejected);
		}
	}

	int ValidationErrors()
	{
		return errors.load();
	}
	bool Test::Take(Fault point)
	{
		return Consume(point);
	}
	void Test::Inject(Test::Fault point)
	{
		fault = point;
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
		auto v = properties.apiVersion;
		return std::to_string(VK_API_VERSION_MAJOR(v)) + "." + std::to_string(VK_API_VERSION_MINOR(v)) + "." + std::to_string(VK_API_VERSION_PATCH(v));
	}

	void Initialize(SDL_Window* native, bool validation, bool player)
	{
		trace::enabled = SDL_getenv("LIGHTSTEAM_RENDER_TRACE") != nullptr;
		++trace::session;
		trace::generation = trace::attempt = 0;
		trace::counts = {};
		validationActive = false;
		ownerThread = SDL_GetCurrentThreadID();
		current = {};
		playerOutput = player;
		presented = 0;
		window = native;
		errors = 0;
		uint32_t count = 0;
		auto names = SDL_Vulkan_GetInstanceExtensions(&count);
		if (!names) throw std::runtime_error(SDL_GetError());
		std::vector<const char*> extensions(names, names + count);
		auto available = Enumerate<VkExtensionProperties>("vkEnumerateInstanceExtensionProperties",
			[](auto count, auto data) { return vkEnumerateInstanceExtensionProperties(nullptr, count, data); });
		maintenance = HasExtension(available, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME) &&
			HasExtension(available, VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME) && fault != Test::Fault::Baseline;
		if (maintenance)
		{
			extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
			extensions.push_back(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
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
			debug.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT |
				VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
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
		FailCreation(Test::Fault::Instance, "vkCreateInstance");
		VkInstance createdInstance{};
		auto result = vkCreateInstance(&ci, nullptr, &createdInstance);
		if (result == VK_ERROR_LAYER_NOT_PRESENT && validation)
		{
			throw std::runtime_error("Install the Vulkan SDK validation layers or set VK_LAYER_PATH to the SDK Bin directory");
		}
		Check(result, "vkCreateInstance");
		instance = createdInstance;
		if (validation)
		{
			debug.messageSeverity &= ~VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
			auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
			if (!create) throw std::runtime_error("Missing debug utils extension");
			FailCreation(Test::Fault::Messenger, "vkCreateDebugUtilsMessengerEXT");
			VkDebugUtilsMessengerEXT createdMessenger{};
			Check(create(instance, &debug, nullptr, &createdMessenger), "vkCreateDebugUtilsMessengerEXT");
			messenger = createdMessenger;
			validationActive = true;
		}
		FailCreation(Test::Fault::Surface, "SDL_Vulkan_CreateSurface");
		VkSurfaceKHR createdSurface{};
		if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &createdSurface))
		{
			throw std::runtime_error(SDL_GetError());
		}
		swap.Surface = createdSurface;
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
		const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME};
		VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR completion{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR};
		if (maintenance)
		{
			auto list = Enumerate<VkExtensionProperties>("vkEnumerateDeviceExtensionProperties",
				[](auto count, auto data) { return vkEnumerateDeviceExtensionProperties(gpu, nullptr, count, data); });
			maintenance = HasExtension(list, deviceExtensions[1]);
			if (maintenance)
			{
				VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &completion};
				vkGetPhysicalDeviceFeatures2(gpu, &caps);
				maintenance = completion.swapchainMaintenance1;
				if (maintenance) features.pNext = &completion;
			}
		}
		dc.enabledExtensionCount = maintenance ? 2 : 1;
		dc.ppEnabledExtensionNames = deviceExtensions;
		dc.queueCreateInfoCount = 1;
		dc.pQueueCreateInfos = &q;
		FailCreation(Test::Fault::Device, "vkCreateDevice");
		VkDevice createdDevice{};
		Check(vkCreateDevice(gpu, &dc, nullptr, &createdDevice), "vkCreateDevice");
		device = createdDevice;
		Presentation::Configure(device, family, maintenance);
		vkGetDeviceQueue(device, family, 0, &queue);
		VmaAllocatorCreateInfo ac{};
		ac.vulkanApiVersion = app.apiVersion;
		ac.instance = instance;
		ac.physicalDevice = gpu;
		ac.device = device;
		FailCreation(Test::Fault::Allocator, "vmaCreateAllocator");
		VmaAllocator createdAllocator{};
		Check(vmaCreateAllocator(&ac, &createdAllocator), "vmaCreateAllocator");
		allocator = createdAllocator;
		// The device check reserves two more samplers for ImGui.
		VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
		sampler.minFilter = sampler.magFilter = VK_FILTER_NEAREST;
		FailCreation(Test::Fault::NearestSampler, "vkCreateSampler(nearest)");
		VkSampler createdSampler{};
		Check(vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(nearest)");
		nearestSampler = createdSampler;
		sampler.minFilter = sampler.magFilter = VK_FILTER_LINEAR;
		Check(Consume(Test::Fault::LinearSampler) ? VK_ERROR_OUT_OF_HOST_MEMORY : vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(linear)");
		linearSampler = createdSampler;
		sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		Check(vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(clamp)");
		linearClamp = createdSampler;
		sampler.minFilter = sampler.magFilter = VK_FILTER_NEAREST;
		Check(vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(nearest clamp)");
		nearestClamp = createdSampler;
		if (validation || trace::enabled)
		{
			fprintf(stderr, "RENDER1 device session=%llu player=%d layer=%s debug_utils=%d gpu=\"%s\" api=%s "
							"driver=%u family=%u dynamic_rendering=1 timestamp_bits=%u period_ns=%g "
							"max_image=%u max_samplers=%u engine_samplers=4 max_ubo=%u alignment=%llu\n",
				trace::session, player,
				validationActive ? layer : "off", messenger != nullptr, properties.deviceName, ApiVersion().c_str(),
				properties.driverVersion, family, timestampBits,
				properties.limits.timestampPeriod, properties.limits.maxImageDimension2D,
				properties.limits.maxSamplerAllocationCount, properties.limits.maxUniformBufferRange,
				(unsigned long long)properties.limits.minUniformBufferOffsetAlignment);
		}
	}

	namespace
	{
		bool dirty = true, vsync = true;
		bool uiReady;
		bool renderOnly;
		VkFramebuffer BenchmarkFramebuffer(uint32_t index);
		void ReleaseBenchmarkImages();

		struct Resource
		{
			virtual ~Resource() = default;
		};

		// Each pool moves with the submission that used it. No query waits on the render path.
		struct Timestamps
		{
			static constexpr uint32_t capacity = 32;
			VkQueryPool pool{};
			uint32_t used{};
			unsigned long long attempt{};
			struct Mark
			{
				const char* name;
				Handle target;
			} marks[capacity]{};

			void Begin(VkCommandBuffer cmd)
			{
				if (!trace::enabled || !timestampBits) return;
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

			void Mark(VkCommandBuffer cmd, const char* name, Handle target = 0)
			{
				if (!pool || used == capacity) return;
				marks[used] = {name, target};
				vkCmdWriteTimestamp(cmd, used ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
					pool, used);
				++used;
			}

			void Collect()
			{
				if (!used) return;
				uint64_t ticks[capacity]{};
				auto result = vkGetQueryPoolResults(device, pool, 0, used, sizeof(ticks), ticks, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
				if (result == VK_SUCCESS)
				{
					const uint64_t mask = UINT64_MAX >> (64 - timestampBits);
					for (uint32_t i = 1; i < used; ++i)
					{
						fprintf(stderr, "RENDER1 gpu session=%llu attempt=%llu op=%s target=%u elapsed_ns=%.0f\n",
							trace::session, attempt, marks[i].name, marks[i].target,
							double((ticks[i] - ticks[i - 1]) & mask) * properties.limits.timestampPeriod);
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
				if (pool) vkDestroyQueryPool(device, pool, nullptr);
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
		void FlushDraws();
		VkPipeline boundPipeline;
		VkBuffer boundMesh;
		MaterialBinding boundMaterial;

		void MemorySnapshot(const char* event)
		{
			if (!trace::enabled || !allocator) return;
			VmaTotalStatistics stats{};
			vmaCalculateStatistics(allocator, &stats);
			auto& total = stats.total.statistics;
			fprintf(stderr, "RENDER1 memory session=%llu attempt=%llu event=%s allocations=%u bytes=%llu blocks=%llu "
							"pending=%zu retired0=%zu retired1=%zu\n",
				trace::session, trace::attempt, event,
				total.allocationCount, (unsigned long long)total.allocationBytes, (unsigned long long)total.blockBytes,
				retiring.size(), flights[0].retired.size(), flights[1].retired.size());
		}

		// A frame fence covers draw data, staging buffers and resources last used in
		// this submission, including any secondary viewports submitted on the queue.
		void WaitFor(Flight& flight)
		{
			if (flight.awaitingTail) throw std::logic_error("Incomplete detached submission requires shutdown");
			if (!flight.pending) return;
			{
				trace::Timer timer{trace::counts.waitNs};
				Check(vkWaitForFences(device, 1, &flight.pending, VK_TRUE, UINT64_MAX), "vkWaitForFences");
			}
			flight.pending = nullptr;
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
			return SDL_GetWindowSizeInPixels(window, &w, &h) && w > 0 && h > 0 &&
				!(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED);
		}

		void DrainSkippedWork();

		void BuildSurface(Presentation::Window& w, const SurfaceChoice& choice, bool secondary)
		{
			const auto& caps = choice.caps;
			VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
			ci.surface = w.Surface;
			ci.minImageCount = choice.count;
			ci.imageFormat = choice.format.format;
			ci.imageColorSpace = choice.format.colorSpace;
			ci.imageExtent = choice.extent;
			ci.imageArrayLayers = 1;
			ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
			if (playerOutput) ci.imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
			ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
			ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
			ci.presentMode = choice.mode;
			ci.clipped = VK_TRUE;
			Presentation::Replace(w, ci, secondary);
			w.SurfaceFormat = choice.format;
			w.PresentMode = choice.mode;
		}

		bool Rebuild()
		{
			int w, h;
			if (!Drawable(w, h)) return false;
			SurfaceChoice choice;
			if (auto reason = InspectSurface(gpu, *imageLimits, {uint32_t(w), uint32_t(h)}, vsync, choice))
			{
				throw std::runtime_error(reason);
			}
			if (!choice.extent.width || !choice.extent.height) return false;
			if (uiReady && swap.SurfaceFormat.format != choice.format.format)
			{
				throw std::runtime_error("Surface format changed. Restart to recreate the UI pipeline.");
			}
			FinishFrames();
			for (auto& f : flights)
			{
				if (!f.frame.CommandPool) Presentation::CreateSlot(f.frame, f.acquire);
			}
			if (renderOnly)
			{
				ReleaseBenchmarkImages();
				swap.AttachmentDesc.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			}
			BuildSurface(swap, choice, false);
			++trace::generation;
			if (trace::enabled)
			{
				fprintf(stderr, "RENDER1 swap session=%llu generation=%llu extent=%dx%d format=%d mode=%d images=%u\n",
					trace::session, trace::generation, swap.Width, swap.Height, swap.SurfaceFormat.format, swap.PresentMode, swap.ImageCount);
			}
			dirty = false;
			return true;
		}
	}

	void SetRenderBenchmark()
	{
		renderOnly = true;
	}
	void FinishFrames()
	{
		for (auto& flight : flights)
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

	Frame BeginFrame()
	{
		RequireOwner();
		if (current.status != FrameStatus::Idle)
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
				fprintf(stderr, "RENDER1 skip session=%llu attempt=%llu reason=%s next_slot=%u\n",
					trace::session, trace::attempt, reason, nextSlot);
			}
			current.status = FrameStatus::Skipped;
			return current;
		};
		int w, h;
		if (Consume(Test::Fault::NoDrawable) || !Drawable(w, h) || (dirty && !Rebuild()))
		{
			return skip("drawable");
		}
		// Command pools and acquire semaphores rotate by CPU slot. Only the
		// framebuffer and the presentation semaphore follow the acquired image.
		WaitFor(flights[nextSlot]);
		if (renderOnly)
		{
			swap.FrameIndex = nextSlot;
		}
		else
		{
			auto acquire = flights[nextSlot].acquire;
			trace::Timer timer{trace::counts.acquireNs};
			auto result = Consume(Test::Fault::AcquireOutOfDate) ? VK_ERROR_OUT_OF_DATE_KHR : Consume(Test::Fault::AcquireLost) ? VK_ERROR_SURFACE_LOST_KHR
				: Consume(Test::Fault::AcquireTimeout)																			? VK_TIMEOUT
																																: Presentation::Acquire(swap, acquire);
			// A suboptimal acquisition still supplies a real image and signaled semaphore.
			if (result == VK_SUCCESS && Consume(Test::Fault::AcquireSuboptimal)) result = VK_SUBOPTIMAL_KHR;
			if (result == VK_TIMEOUT || result == VK_NOT_READY) return skip("timeout");
			if (result == VK_ERROR_OUT_OF_DATE_KHR)
			{
				Resize();
				return skip("out_of_date");
			}
			if (result == VK_SUBOPTIMAL_KHR) Resize();
			else Check(result, "vkAcquireNextImageKHR");
		}
		slot = nextSlot;
		boundPipeline = nullptr;
		boundMesh = nullptr;
		boundMaterial = {};
		ResetDraws();
		auto& frame = flights[slot].frame;
		Check(vkResetCommandPool(device, frame.CommandPool, 0), "vkResetCommandPool");
		commands = frame.CommandBuffer;
		VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
		begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		Check(vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer");
		auto& times = flights[slot].graphicsTimes;
		times.Begin(commands);
		times.Mark(commands, "start");
		current = {renderOnly ? FrameStatus::Offscreen : FrameStatus::Ready, slot, serial};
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
		const bool platforms = data && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable);
		if (token.status == FrameStatus::Skipped)
		{
			if (platforms) ImGui::UpdatePlatformWindows();
			DrainSkippedWork();
			if (trace::enabled)
			{
				const auto& c = trace::counts;
				fprintf(stderr, "RENDER1 skipped session=%llu attempt=%llu streams=%u draws=%u uploads=%u "
								"upload_bytes=%llu wait_ns=%llu acquire_ns=%llu\n",
					trace::session, trace::attempt, c.streamWrites,
					c.draws, c.uploads, c.uploadBytes, c.waitNs, c.acquireNs);
				trace::counts = {};
			}
			current = {};
			return;
		}

		auto& flight = flights[slot];
		auto& frame = flights[slot].frame;
		const bool blit = playerOutput && !data;
		if (blit)
		{
			BlitGame(gameTarget);
		}
		else
		{
			VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
			pass.renderPass = swap.RenderPass;
			pass.framebuffer = renderOnly ? BenchmarkFramebuffer(slot) : swap.Frames[swap.FrameIndex].Framebuffer;
			pass.renderArea.extent = {uint32_t(swap.Width), uint32_t(swap.Height)};
			pass.clearValueCount = 1;
			pass.pClearValues = &swap.ClearValue;
			vkCmdBeginRenderPass(commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
			if (data) ImGui_ImplVulkan_RenderDrawData(data, commands);
			vkCmdEndRenderPass(commands);
		}
		flight.graphicsTimes.Mark(commands, blit ? "blit" : "ui");
		Check(vkEndCommandBuffer(commands), "vkEndCommandBuffer");
		FlushDraws();

		if (platforms) ImGui::UpdatePlatformWindows();
		const bool detached = platforms && ImGui::GetPlatformIO().Viewports.Size > 1;
		const bool tailFence = detached || fault == Test::Fault::Tail;
		VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
		VkPipelineStageFlags stage = blit ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		if (!renderOnly)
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
			Check(Consume(Test::Fault::DeviceLost) ? VK_ERROR_DEVICE_LOST : Consume(Test::Fault::Submit) ? VK_ERROR_OUT_OF_HOST_MEMORY
																										 : vkQueueSubmit(queue, 1, &submit, tailFence ? VK_NULL_HANDLE : frame.Fence),
				"vkQueueSubmit");
		}
		flight.awaitingTail = tailFence;
		if (!tailFence) flight.pending = frame.Fence;
		flight.retired.swap(retiring);
		if (trace::enabled)
		{
			if (uploads) std::swap(transferTimes, flight.uploadTimes);
			flight.graphicsTimes.attempt = flight.uploadTimes.attempt = trace::attempt;
		}
		flight.transfers = uploads;
		uploads = commands = nullptr;

		VkResult presentResult = VK_SUCCESS;
		if (renderOnly)
		{
			++presented;
		}
		else
		{
			VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
			info.waitSemaphoreCount = info.swapchainCount = 1;
			info.pWaitSemaphores = submit.pSignalSemaphores;
			info.pSwapchains = &swap.Swapchain;
			info.pImageIndices = &swap.FrameIndex;
			trace::Timer timer{trace::counts.presentNs};
			auto result = Presentation::Present(swap, queue, info);
			// Keep the real semaphore wait and presentation lifetime for simulated results.
			if (result == VK_SUCCESS)
			{
				if (Consume(Test::Fault::PresentOutOfDate)) result = VK_ERROR_OUT_OF_DATE_KHR;
				else if (Consume(Test::Fault::PresentSuboptimal)) result = VK_SUBOPTIMAL_KHR;
				else if (Consume(Test::Fault::PresentLost)) result = VK_ERROR_SURFACE_LOST_KHR;
			}
			presentResult = result;
			if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) Resize();
			else Check(result, "vkQueuePresentKHR");
			if (result != VK_ERROR_OUT_OF_DATE_KHR) ++presented;
		}
		if (tailFence)
		{
			if (detached) ImGui::RenderPlatformWindowsDefault();
			// Fence the tail of the same queue, including the detached windows.
			Check(Consume(Test::Fault::Tail) ? VK_ERROR_OUT_OF_HOST_MEMORY : vkQueueSubmit(queue, 0, nullptr, frame.Fence), "vkQueueSubmit(tail)");
			flight.pending = frame.Fence;
			flight.awaitingTail = false;
		}
		nextSlot = (slot + 1) % framesInFlight;
		current = {};
		if (trace::enabled)
		{
			auto& c = trace::counts;
			fprintf(stderr, "RENDER1 submitted session=%llu attempt=%llu generation=%llu slot=%u image=%u "
							"offscreen=%d detached=%d present_result=%d counted=%llu retained=%zu targets=%u draws=%u triangles=%u "
							"mesh_binds=%u pipeline_binds=%u variants=%u probes=%u hits=%u sets=%u uniform_bytes=%llu "
							"uploads=%u upload_bytes=%llu streams=%u stream_bytes=%llu candidates=%u visible=%u "
							"wait_ns=%llu acquire_ns=%llu submit_ns=%llu present_ns=%llu descriptors_ns=%llu pipeline_ns=%llu\n",
				trace::session, trace::attempt, trace::generation, slot, swap.FrameIndex, renderOnly, detached,
				presentResult, (unsigned long long)presented, flight.retired.size(), c.targets, c.draws, c.triangles,
				c.meshBinds, c.pipelineBinds, c.variants, c.probes, c.hits, c.sets, c.uniformBytes,
				c.uploads, c.uploadBytes, c.streamWrites, c.streamBytes, c.candidates, c.visible,
				c.waitNs, c.acquireNs, c.submitNs, c.presentNs, c.descriptorsNs, c.pipelineNs);
			c = {};
			if (trace::attempt == 1 || trace::attempt % 60 == 0) MemorySnapshot("submit");
		}
	}

	namespace
	{
		std::unordered_map<Handle, std::unique_ptr<Resource>> resources;
		Handle nextHandle = 1;

		template<class T> T* Find(Handle h)
		{
			auto it = resources.find(h);
			return it != resources.end() ? dynamic_cast<T*>(it->second.get()) : nullptr;
		}

		Handle Store(std::unique_ptr<Resource> resource)
		{
			auto h = nextHandle++;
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
				if (buffer) vmaDestroyBuffer(allocator, buffer, memory);
			}

			void Create(VkDeviceSize bytes, VkBufferUsageFlags usage, Access access)
			{
				const bool host = access != Access::Device;
				VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
				info.size = bytes;
				info.usage = usage;
				VmaAllocationCreateInfo alloc{};
				alloc.usage = host ? VMA_MEMORY_USAGE_AUTO : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
				if (host) alloc.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | (access == Access::Read ? VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT : VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
				VmaAllocationInfo result{};
				Check(vmaCreateBuffer(allocator, &info, &alloc, &buffer, &memory, &result), "vmaCreateBuffer");
				mapped = result.pMappedData;
				if (host && !mapped) throw std::runtime_error("VMA did not map the requested host buffer");
				if (trace::enabled && access == Access::Read)
				{
					VkMemoryPropertyFlags flags;
					vmaGetAllocationMemoryProperties(allocator, memory, &flags);
					fprintf(stderr, "RENDER1 readback session=%llu attempt=%llu bytes=%llu coherent=%d cached=%d\n",
						trace::session, trace::attempt, (unsigned long long)bytes, !!(flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT),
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
			auto result = Consume(Test::Fault::Readback) ? VK_ERROR_OUT_OF_HOST_MEMORY : vkQueueSubmit(queue, 1, &submit, done);
			if (result != VK_SUCCESS)
			{
				vkDestroyFence(device, done, nullptr);
				Check(result, "vkQueueSubmit(transfer)");
			}
			result = vkWaitForFences(device, 1, &done, VK_TRUE, UINT64_MAX);
			if (result != VK_SUCCESS) vkDeviceWaitIdle(device);
			vkDestroyFence(device, done, nullptr);
			Check(result, "vkWaitForFences(transfer)");
			transferTimes.Collect();
			vkFreeCommandBuffers(device, uploadPool, 1, &uploads);
			uploads = nullptr;
			current = previous;
		}

		void DrainSkippedWork()
		{
			if (!uploads && retiring.empty()) return;
			// Outside the steady frame path, cap accumulation at one skipped update.
			// There are no frame commands referencing these resources on a skip.
			if (uploads) FlushTransfers("suspended_uploads");
			FinishFrames();
			retiring.clear();
			if (trace::enabled) MemorySnapshot("suspended");
		}

		void RequireReadback()
		{
			RequireOwner();
			if (current.status != FrameStatus::Idle)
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
			barrier.size = VkDeviceSize(region.imageExtent.width) * region.imageExtent.height * 4;
			vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
				0, 0, nullptr, 1, &barrier, 0, nullptr);
		}

		void FinishReadback(Buffer& result, void* destination, size_t bytes)
		{
			FlushTransfers("readback_and_pending_uploads");
			Check(Consume(Test::Fault::Invalidate) ? VK_ERROR_MEMORY_MAP_FAILED : vmaInvalidateAllocation(allocator, result.memory, 0, bytes), "vmaInvalidateAllocation");
			memcpy(destination, result.mapped, bytes);
		}

		struct Mesh : Resource
		{
			Buffer data;
			VkDescriptorPool skinPool{};
			VkDescriptorSet skinSet{};
			~Mesh() override
			{
				if (skinPool) vkDestroyDescriptorPool(device, skinPool, nullptr);
			}
			uint32_t streamSlot = framesInFlight;
			VkDeviceSize capacity{};
			VkDeviceSize indexOffset{};
			uint32_t vertices{}, indices{};
		};

		struct SkinPipeline
		{
			VkDescriptorSetLayout set{};
			VkPipelineLayout layout{};
			VkPipeline pipeline{};

			~SkinPipeline()
			{
				if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
				if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
				if (set) vkDestroyDescriptorSetLayout(device, set, nullptr);
			}

			void Create()
			{
				VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT};
				VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
				info.bindingCount = 1;
				info.pBindings = &binding;
				Check(vkCreateDescriptorSetLayout(device, &info, nullptr, &set), "Skin descriptor layout");
				VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, 16};
				VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
				pl.setLayoutCount = 1;
				pl.pSetLayouts = &set;
				pl.pushConstantRangeCount = 1;
				pl.pPushConstantRanges = &range;
				Check(vkCreatePipelineLayout(device, &pl, nullptr, &layout), "Skin pipeline layout");
				VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
				module.codeSize = sizeof(skinningSpirv);
				module.pCode = skinningSpirv;
				VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
				ci.layout = layout;
				ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
				ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
				ci.stage.pName = "Skin";
				Check(vkCreateShaderModule(device, &module, nullptr, &ci.stage.module), "Skin shader");
				auto status = vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline);
				vkDestroyShaderModule(device, ci.stage.module, nullptr);
				Check(status, "Skin pipeline");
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
		std::unique_ptr<SkinPipeline> skinPipeline;
		struct SkinJob
		{
			VkDescriptorSet set;
			uint32_t groups;
			uint32_t constants[4];
		};
		std::vector<SkinJob> skinJobs;

		void DispatchSkins(VkCommandBuffer cmd)
		{
			if (skinJobs.empty()) return;
			// Each job writes a separate stream. Synchronize once for the whole list.
			VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
			ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			ready.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
			vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
				VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
				0, 1, &ready, 0, nullptr, 0, nullptr);
			auto layout = skinPipeline->layout;
			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, skinPipeline->pipeline);
			for (auto& job : skinJobs)
			{
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &job.set, 0, nullptr);
				vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof job.constants, job.constants);
				vkCmdDispatch(cmd, job.groups, 1, 1);
			}
			VkMemoryBarrier done{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
			done.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
			done.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
			vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
				0, 1, &done, 0, nullptr, 0, nullptr);
			skinJobs.clear();
		}
	}

	uint64_t SkinDispatches()
	{
		return skinDispatches;
	}

	bool ComputeSkin(Handle& handle, const std::vector<VertexData>& vertices, const std::vector<uint32_t>& indices,
		const std::vector<Animation::Influence>& influences, const std::vector<JointData>& joints, bool updateSource)
	{
		static_assert(sizeof(VertexData) == 32 && sizeof(Animation::Influence) == 64 && sizeof(JointData) == 96);
		RequireOwner();
		if (!computeQueue || !Recording() || vertices.empty() || joints.empty() || vertices.size() != influences.size()) return false;
		size_t vertexBytes = vertices.size() * sizeof(VertexData);
		size_t weights = vertexBytes + indices.size() * sizeof(uint32_t);
		size_t palette = weights + influences.size() * sizeof(Animation::Influence);
		size_t source = palette + joints.size() * sizeof(JointData);
		size_t bytes = source + vertexBytes;
		size_t groups = (vertices.size() + 63) / 64;
		if (bytes > properties.limits.maxStorageBufferRange || groups > properties.limits.maxComputeWorkGroupCount[0]) return false;
		if (!skinPipeline)
		{
			auto pipeline = std::make_unique<SkinPipeline>();
			pipeline->Create();
			skinPipeline = std::move(pipeline);
		}
		auto* mesh = Find<Mesh>(handle);
		if (!mesh || !mesh->skinSet || mesh->capacity != bytes)
		{
			auto fresh = std::make_unique<Mesh>();
			fresh->capacity = bytes;
			fresh->streamSlot = current.slot;
			fresh->data.Create(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
				VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Device);
			skinPipeline->Bind(*fresh, bytes);
			updateSource = true;
			Destroy(handle);
			mesh = fresh.get();
			handle = Store(std::move(fresh));
		}
		if (mesh->streamSlot != current.slot) throw std::logic_error("Wrong flight for skinning");
		mesh->vertices = uint32_t(vertices.size());
		mesh->indices = uint32_t(indices.size());
		mesh->indexOffset = vertexBytes;
		// Keep the bind pose and output on the device. Only the palette normally changes.
		size_t jointBytes = source - palette;
		std::unique_ptr<Buffer> staging;
		if (updateSource)
		{
			staging = std::make_unique<Buffer>();
			staging->Create(bytes - vertexBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Buffer::Access::Write);
			if (!indices.empty()) staging->Write(indices.data(), weights - vertexBytes);
			staging->Write(influences.data(), palette - weights, weights - vertexBytes);
			staging->Write(joints.data(), jointBytes, palette - vertexBytes);
			staging->Write(vertices.data(), vertexBytes, source - vertexBytes);
		}
		// The upload list is submitted before all camera passes on this flight.
		Upload([&](VkCommandBuffer cmd)
		{
			if (staging)
			{
				VkBufferCopy copy{0, vertexBytes, bytes - vertexBytes};
				vkCmdCopyBuffer(cmd, staging->buffer, mesh->data.buffer, 1, &copy);
				retiring.push_back(std::move(staging));
			}
			else
			{
				for (size_t offset = 0; offset < jointBytes; offset += 65536)
				{
					auto* data = reinterpret_cast<const uint8_t*>(joints.data()) + offset;
					vkCmdUpdateBuffer(cmd, mesh->data.buffer, palette + offset, std::min<size_t>(jointBytes - offset, 65536), data);
				}
			}
			skinJobs.push_back({mesh->skinSet, uint32_t(groups),
				{mesh->vertices, uint32_t(weights), uint32_t(palette), uint32_t(joints.size() - 1)}});
		});
		++skinDispatches;
		return true;
	}

	Handle CreateMesh(const VertexData* vertices, size_t count, const uint32_t* indices, size_t indexCount)
	{
		if (!vertices || !count) return 0;
		for (size_t i = 0; i < indexCount; ++i)
		{
			if (!indices || indices[i] >= count) throw std::runtime_error("Mesh index out of bounds");
		}
		auto mesh = std::make_unique<Mesh>();
		mesh->vertices = uint32_t(count);
		mesh->indices = uint32_t(indexCount);
		mesh->indexOffset = count * sizeof(VertexData);
		size_t bytes = mesh->indexOffset + indexCount * sizeof(uint32_t);
		if (trace::enabled)
		{
			++trace::counts.uploads;
			trace::counts.uploadBytes += bytes;
		}
		auto staging = std::make_unique<Buffer>();
		FailCreation(Test::Fault::UploadBuffer, "vmaCreateBuffer(upload)");
		staging->Create(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Buffer::Access::Write);
		staging->Write(vertices, mesh->indexOffset);
		if (indexCount) staging->Write(indices, bytes - mesh->indexOffset, mesh->indexOffset);
		mesh->data.Create(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Device);
		Upload([&](VkCommandBuffer cmd)
		{
			VkBufferCopy copy{0, 0, bytes};
			vkCmdCopyBuffer(cmd, staging->buffer, mesh->data.buffer, 1, &copy);
			VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
			vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
				0, 1, &barrier, 0, nullptr, 0, nullptr);
		});
		retiring.push_back(std::move(staging));
		return Store(std::move(mesh));
	}

	// Use a separate mapped mesh per frame slot. beginFrame waits for its previous use.
	void StreamMesh(Handle& slotMesh, const std::vector<VertexData>& vertices, const std::vector<uint32_t>& indices)
	{
		RequireOwner();
		if (!Recording() || vertices.empty()) return;
		size_t vertexBytes = vertices.size() * sizeof(VertexData);
		size_t bytes = vertexBytes + indices.size() * sizeof(uint32_t);
		if (trace::enabled)
		{
			++trace::counts.streamWrites;
			trace::counts.streamBytes += bytes;
		}
		auto mesh = Find<Mesh>(slotMesh);
		if (mesh && mesh->data.mapped && mesh->streamSlot != current.slot)
		{
			throw std::logic_error("Streaming mesh belongs to a different flight");
		}
		if (!mesh || !mesh->data.mapped || mesh->capacity < bytes)
		{
			Destroy(slotMesh);
			auto fresh = std::make_unique<Mesh>();
			fresh->streamSlot = current.slot;
			fresh->capacity = std::max<size_t>(4096, bytes + bytes / 2);
			fresh->data.Create(fresh->capacity, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, Buffer::Access::Write);
			mesh = fresh.get();
			slotMesh = Store(std::move(fresh));
		}
		mesh->vertices = uint32_t(vertices.size());
		mesh->indices = uint32_t(indices.size());
		mesh->indexOffset = vertexBytes;
		mesh->data.Write(vertices.data(), vertexBytes);
		if (!indices.empty()) mesh->data.Write(indices.data(), bytes - vertexBytes, vertexBytes);
	}

	void Destroy(Handle h)
	{
		auto it = resources.find(h);
		if (it == resources.end()) return;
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
			VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
			~Image()
			{
				if (view) vkDestroyImageView(device, view, nullptr);
				if (shaded) vkDestroyImageView(device, shaded, nullptr);
				if (image) vmaDestroyImage(allocator, image, allocation);
			}

			void Create(VkExtent2D extent, VkFormat format, VkImageUsageFlags usage, bool shadedView = false)
			{
				aspect = format == depthFormat ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
				VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
				ci.imageType = VK_IMAGE_TYPE_2D;
				ci.format = format;
				ci.extent = {extent.width, extent.height, 1};
				ci.mipLevels = ci.arrayLayers = 1;
				ci.samples = VK_SAMPLE_COUNT_1_BIT;
				ci.usage = usage;
				VkImageFormatListCreateInfo formats{VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO};
				if (shadedView)
				{
					formats.viewFormatCount = 2;
					formats.pViewFormats = colorViews;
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
				vi.format = format;
				vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
				vi.subresourceRange = {aspect, 0, 1, 0, 1};
				if (aspect == VK_IMAGE_ASPECT_DEPTH_BIT) FailCreation(Test::Fault::DepthView, "vkCreateImageView(depth)");
				VkImageView createdView{};
				Check(vkCreateImageView(device, &vi, nullptr, &createdView), "vkCreateImageView");
				view = createdView;
				if (!shadedView) return;
				vi.format = shadedFormat;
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
						case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
							return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT};
						case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
							return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT};
						case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
							return {VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
								VK_ACCESS_SHADER_READ_BIT};
						case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
							return {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
								VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
						case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
							return {VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
								VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
						default: throw std::logic_error("Unsupported image transition");
					}
				};
				auto src = scope(layout);
				auto dst = scope(next);
				VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
				barrier.srcAccessMask = src.access;
				barrier.dstAccessMask = dst.access;
				barrier.oldLayout = layout;
				barrier.newLayout = next;
				barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
				barrier.image = image;
				barrier.subresourceRange = {aspect, 0, 1, 0, 1};
				vkCmdPipelineBarrier(cmd, src.stage, dst.stage,
					0, 0, nullptr, 0, nullptr, 1, &barrier);
				layout = next;
			}
		};

		struct BenchmarkImage
		{
			Image color;
			VkFramebuffer framebuffer{};
			~BenchmarkImage()
			{
				if (framebuffer) vkDestroyFramebuffer(device, framebuffer, nullptr);
			}
		};
		std::vector<std::unique_ptr<BenchmarkImage>> benchmarkImages;

		VkFramebuffer BenchmarkFramebuffer(uint32_t index)
		{
			benchmarkImages.resize(framesInFlight);
			auto& target = benchmarkImages.at(index);
			if (!target)
			{
				target = std::make_unique<BenchmarkImage>();
				VkExtent2D extent{uint32_t(swap.Width), uint32_t(swap.Height)};
				target->color.Create(extent, swap.SurfaceFormat.format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
				VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
				info.renderPass = swap.RenderPass;
				info.attachmentCount = 1;
				info.pAttachments = &target->color.view;
				info.width = extent.width;
				info.height = extent.height;
				info.layers = 1;
				Check(vkCreateFramebuffer(device, &info, nullptr, &target->framebuffer), "vkCreateFramebuffer");
			}
			return target->framebuffer;
		}

		void ReleaseBenchmarkImages()
		{
			benchmarkImages.clear();
		}

		struct Texture : Resource
		{
			Image color, depth;
			VkExtent2D extent;
			VkSampler sampler{};
			VkDescriptorSet ui{};
			uint64_t registration{};
			bool blank = false;
			~Texture()
			{
				if (ui && uiReady && registration == uiGeneration)
				{
					ImGui_ImplVulkan_RemoveTexture(ui);
					--uiTextureCount;
				}
			}
			Texture(int w, int h, bool nearest, bool target)
			{
				if (w < 1 || h < 1) throw std::runtime_error("Invalid texture extent");
				extent = {uint32_t(w), uint32_t(h)};
				if (target)
				{
					if (!Fits(extent, imageLimits->framebuffer) || !Fits(extent, imageLimits->target) ||
						!Fits(extent, imageLimits->depth)) throw std::runtime_error("Unsupported render target extent");
				}
				else if (!Fits(extent, imageLimits->sampled)) throw std::runtime_error("Unsupported texture extent");
				color.Create(extent, colorFormat, target ? targetUsage : sampledUsage, true);
				if (target) depth.Create(extent, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
				sampler = nearest ? nearestSampler : linearSampler;
			}
		};

		// Game cameras use the same bottom-up texture coordinates as the Game panel.
		void BlitGame(Handle target)
		{
			auto t = Find<Texture>(target);
			if (!t) throw std::runtime_error("Missing game camera render target.");
			auto dst = swap.Frames[swap.FrameIndex].Backbuffer;
			VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
			barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
			barrier.image = dst;
			barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
			barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
			barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			// Match the acquisition semaphore wait stage before changing swapchain layout.
			vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
				0, 0, nullptr, 0, nullptr, 1, &barrier);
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
			vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
				0, 0, nullptr, 0, nullptr, 1, &barrier);
		}

		Texture* Sample(Handle h)
		{
			if (auto t = Find<Texture>(h)) return t;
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
		if (!uiReady) return 0;
		auto t = Sample(h);
		if (!t->ui || t->registration != uiGeneration)
		{
			if (uiTextureCount >= uiTextureLimit)
			{
				Check(VK_ERROR_OUT_OF_POOL_MEMORY, "ImGui texture registration");
			}
			t->ui = ImGui_ImplVulkan_AddTexture(t->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			if (!t->ui) throw std::runtime_error("UI sampled image descriptor unavailable");
			++uiTextureCount;
			t->registration = uiGeneration;
		}
		return reinterpret_cast<uint64_t>(t->ui);
	}

	Handle CreateTexture(int w, int h, const void* rgba, bool nearest)
	{
		if (!rgba) return 0;
		auto texture = std::make_unique<Texture>(w, h, nearest, false);
		auto staging = std::make_unique<Buffer>();
		size_t bytes = size_t(w) * h * 4;
		if (trace::enabled)
		{
			++trace::counts.uploads;
			trace::counts.uploadBytes += bytes;
		}
		FailCreation(Test::Fault::UploadBuffer, "vmaCreateBuffer(upload)");
		staging->Create(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Buffer::Access::Write);
		staging->Write(rgba, bytes);
		Upload([&](VkCommandBuffer cmd)
		{
			auto& dst = texture->color;
			dst.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			VkBufferImageCopy copy{};
			copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
			copy.imageExtent = {uint32_t(w), uint32_t(h), 1};
			vkCmdCopyBufferToImage(cmd, staging->buffer, dst.image, dst.layout, 1, &copy);
			dst.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		});
		retiring.push_back(std::move(staging));
		return Store(std::move(texture));
	}

	static std::vector<uint32_t> ReadPixels(Handle handle, bool centerOnly)
	{
		RequireReadback();
		auto& t = *resources.at(handle);
		auto& image = dynamic_cast<Texture&>(t);
		Buffer result;
		const size_t count = centerOnly ? 1 : size_t(image.extent.width) * image.extent.height;
		const auto bytes = count * sizeof(uint32_t);
		std::vector<uint32_t> pixels(count);
		result.Create(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Read);
		Upload([&](VkCommandBuffer cmd)
		{
			image.color.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			VkBufferImageCopy copy{};
			if (centerOnly)
			{
				copy.imageOffset = {int(image.extent.width / 2), int(image.extent.height / 2), 0};
				copy.imageExtent = {1, 1, 1};
			}
			else copy.imageExtent = {image.extent.width, image.extent.height, 1};
			copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
			CopyToHost(cmd, image.color.image, copy, result);
			image.color.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		});
		FinishReadback(result, pixels.data(), bytes);
		return pixels;
	}

	uint32_t ReadCenter(Handle h)
	{
		return ReadPixels(h, true).front();
	}
	std::vector<uint32_t> Test::Rgba(Handle h)
	{
		return ReadPixels(h, false);
	}

	std::vector<uint8_t> CaptureCamera(Handle handle, int& width, int& height)
	{
		auto* texture = Find<Texture>(handle);
		if (!texture || !texture->depth.view || texture->color.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
		{
			throw std::runtime_error("Camera has no rendered frame.");
		}
		width = int(texture->extent.width);
		height = int(texture->extent.height);
		auto pixels = ReadPixels(handle, false);
		std::vector<uint8_t> rgba(pixels.size() * 4);
		for (int y = 0; y < height; ++y)
		{
			memcpy(rgba.data() + size_t(y) * width * 4, pixels.data() + size_t(height - 1 - y) * width, size_t(width) * 4);
		}
		for (size_t i = 3; i < rgba.size(); i += 4)
		{
			rgba[i] = 255;
		}
		return rgba;
	}

	std::vector<uint8_t> CapturePanel(ImDrawData& panel, int width, int height)
	{
		const auto format = swap.SurfaceFormat.format;
		bool bgra = format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB;
		if (!bgra && format != colorFormat && format != VK_FORMAT_R8G8B8A8_SRGB)
		{
			throw std::runtime_error("Unsupported panel pixel format.");
		}
		if (width < 1 || height < 1 || uint64_t(width) * height > 100000000 || !panel.TotalVtxCount)
		{
			throw std::runtime_error("No readable panel content.");
		}
		// The ImGui backend rotates its own upload buffers. Finish the main and detached
		// submissions before replaying only the selected lists into a cleared image.
		RequireReadback();
		VkExtent2D extent{uint32_t(width), uint32_t(height)};
		VkImageFormatProperties panelLimits{};
		if (!Fits(extent, imageLimits->framebuffer) || !ImageSupport(gpu, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, panelLimits) || !Fits(extent, panelLimits))
		{
			throw std::runtime_error("Unsupported panel extent or transfer format");
		}
		struct Pass
		{
			VkRenderPass handle{};
			~Pass()
			{
				if (handle) vkDestroyRenderPass(device, handle, nullptr);
			}
		} pass;
		auto attachment = swap.AttachmentDesc;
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
		Check(vkCreateRenderPass(device, &info, nullptr, &pass.handle), "vkCreateRenderPass");
		BenchmarkImage target;
		target.color.Create(extent, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
		VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
		fb.renderPass = pass.handle;
		fb.attachmentCount = fb.layers = 1;
		fb.pAttachments = &target.color.view;
		fb.width = extent.width;
		fb.height = extent.height;
		Check(vkCreateFramebuffer(device, &fb, nullptr, &target.framebuffer), "vkCreateFramebuffer");
		Buffer result;
		const auto bytes = size_t(width) * height * 4;
		std::vector<uint8_t> rgba(bytes);
		result.Create(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Read);
		Upload([&](VkCommandBuffer cmd)
		{
			auto bg = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
			VkClearValue clear{};
			clear.color = {{bg.x, bg.y, bg.z, 1.f}};
			VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
			begin.renderPass = pass.handle;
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
			if (bgra) std::swap(rgba[i], rgba[i + 2]);
			rgba[i + 3] = 255;
		}
		return rgba;
	}

	bool HasImageDetail(Handle h)
	{
		if (!IsTexture(h)) return false;
		auto pixels = ReadPixels(h, false);
		return std::any_of(pixels.begin(), pixels.end(), [&](uint32_t p) { return p != pixels.front(); });
	}

	namespace
	{
		// The view and object sets have one layout for every program. Set 0 therefore
		// stays bound while pipelines change.
		struct SharedLayouts
		{
			VkDescriptorSetLayout block{};
			VkPipelineLayout view{};
			~SharedLayouts()
			{
				if (view) vkDestroyPipelineLayout(device, view, nullptr);
				if (block) vkDestroyDescriptorSetLayout(device, block, nullptr);
			}
		};
		std::unique_ptr<SharedLayouts> sharedLayouts;

		const SharedLayouts& Layouts()
		{
			if (sharedLayouts) return *sharedLayouts;
			auto layouts = std::make_unique<SharedLayouts>();
			VkDescriptorSetLayoutBinding entry{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr};
			VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
			set.bindingCount = 1;
			set.pBindings = &entry;
			Check(vkCreateDescriptorSetLayout(device, &set, nullptr, &layouts->block), "vkCreateDescriptorSetLayout(shared)");
			VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
			info.setLayoutCount = 1;
			info.pSetLayouts = &layouts->block;
			Check(vkCreatePipelineLayout(device, &info, nullptr, &layouts->view), "vkCreatePipelineLayout(view)");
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
				case CullMode::Off: return VK_CULL_MODE_NONE;
				case CullMode::Front: return VK_CULL_MODE_FRONT_BIT;
				default: return VK_CULL_MODE_BACK_BIT;
			}
		}

		struct Pipeline : Resource
		{
			VkShaderModule stages[2]{};
			std::string entries[2];
			VkDescriptorSetLayout materialLayout{};
			VkPipelineLayout layout{};
			std::map<uint32_t, VkPipeline> variants;
			std::array<uint32_t, 3> inputs{};
			std::vector<TextureField> textures;
			uint32_t bytes{};
			bool usesView{}, usesObject{};
			~Pipeline()
			{
				for (auto& [key, pipeline] : variants)
				{
					vkDestroyPipeline(device, pipeline, nullptr);
				}
				for (auto m : stages)
				{
					if (m) vkDestroyShaderModule(device, m, nullptr);
				}
				if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
				if (materialLayout) vkDestroyDescriptorSetLayout(device, materialLayout, nullptr);
			}

			bool HasMaterial() const { return bytes || !textures.empty(); }

			void Init(const Program& program)
			{
				inputs = program.inputs;
				textures = program.textures;
				bytes = program.blockSize;
				usesView = program.usesView;
				usesObject = program.usesObject;
				if (bytes > properties.limits.maxUniformBufferRange) throw std::runtime_error("Material exceeds the uniform limit");
				std::vector<VkDescriptorSetLayoutBinding> slots;
				if (bytes) slots.push_back({materialBlockBinding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr});
				for (auto& field : textures)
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
				const VkDescriptorSetLayout sets[]{Layouts().block, materialLayout, Layouts().block};
				VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
				pl.setLayoutCount = 3;
				pl.pSetLayouts = sets;
				Check(vkCreatePipelineLayout(device, &pl, nullptr, &layout), "vkCreatePipelineLayout");
				for (int i = 0; i < 2; ++i)
				{
					const auto& code = i ? program.fragment : program.vertex;
					entries[i] = i ? program.fragmentEntry : program.vertexEntry;
					VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
					module.codeSize = code.size() * sizeof(uint32_t);
					module.pCode = code.data();
					if (i == 1) FailCreation(Test::Fault::FragmentModule, "vkCreateShaderModule(fragment)");
					Check(vkCreateShaderModule(device, &module, nullptr, &stages[i]), "vkCreateShaderModule");
				}
			}

			VkPipeline Get(const DrawOptions& options)
			{
				const auto& state = options.state;
				const uint32_t key = uint32_t(state.blend) | (uint32_t(state.cull) << 4) | (state.depthWrite ? 1u << 8 : 0) |
									 (options.depthTest ? 1u << 9 : 0) | (options.lines ? 1u << 10 : 0) |
									 (options.surfaceOverlay ? 1u << 11 : 0) | (options.writeAlpha ? 1u << 12 : 0);
				if (auto it = variants.find(key); it != variants.end()) return it->second;
				trace::Timer timer{trace::counts.pipelineNs};
				if (trace::enabled) ++trace::counts.variants;
				VkPipelineShaderStageCreateInfo shaders[2]{};
				for (int i = 0; i < 2; ++i)
				{
					shaders[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
					shaders[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
					shaders[i].module = stages[i];
					shaders[i].pName = entries[i].c_str();
				}
				VkVertexInputBindingDescription binding{0, sizeof(VertexData), VK_VERTEX_INPUT_RATE_VERTEX};
				VkVertexInputAttributeDescription attributes[3]{};
				VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
				vi.vertexBindingDescriptionCount = 1;
				vi.pVertexBindingDescriptions = &binding;
				vi.pVertexAttributeDescriptions = attributes;
				for (uint32_t i = 0; i < 3; ++i)
				{
					if (inputs[i] == unused) continue;
					attributes[vi.vertexAttributeDescriptionCount++] = {inputs[i], 0, i == 2 ? VK_FORMAT_R32G32_SFLOAT : VK_FORMAT_R32G32B32_SFLOAT, i * 12};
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
				raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
				raster.cullMode = CullFlags(state.cull);
				VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
				depth.depthTestEnable = options.depthTest;
				depth.depthWriteEnable = options.depthTest && state.depthWrite;
				depth.depthCompareOp = options.surfaceOverlay ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_LESS;
				if (options.surfaceOverlay)
				{
					raster.depthBiasEnable = true;
					raster.depthBiasConstantFactor = -2.f;
					raster.depthBiasSlopeFactor = -1.f;
				}
				VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
				ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
				auto color = BlendState(state.blend);
				if (options.writeAlpha)
					color.colorWriteMask |= VK_COLOR_COMPONENT_A_BIT;
				VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
				blend.attachmentCount = 1;
				blend.pAttachments = &color;
				VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
				rendering.colorAttachmentCount = 1;
				rendering.pColorAttachmentFormats = &shadedFormat;
				rendering.depthAttachmentFormat = depthFormat;
				VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering};
				ci.stageCount = 2;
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
				FailCreation(Test::Fault::Pipeline, "vkCreateGraphicsPipelines");
				VkPipeline pipeline{};
				Check(vkCreateGraphicsPipelines(device, nullptr, 1, &ci, nullptr, &pipeline), "vkCreateGraphicsPipelines");
				variants.emplace(key, pipeline);
				return pipeline;
			}
		};

		// Each slot has independent descriptor pools and uniform memory.
		struct Batch
		{
			using Images = std::array<std::pair<VkImageView, VkSampler>, maxTextures>;
			std::map<std::pair<VkDescriptorSetLayout, Images>, VkDescriptorSet> sets;
			VkDescriptorSet view{}, object{};
			VkDescriptorPool pool{};
			Buffer data;
			uint32_t writes = 0, used = 0;
			static constexpr unsigned capacity = 1024 * 1024;
			static constexpr uint32_t maxSets = 256;
			Batch()
			{
				data.Create(capacity, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Access::Write);
				VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, maxSets + 2},
					{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, maxSets * maxTextures},
					{VK_DESCRIPTOR_TYPE_SAMPLER, maxSets * maxTextures}};
				VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
				ci.maxSets = maxSets + 2;
				ci.poolSizeCount = 3;
				ci.pPoolSizes = sizes;
				Check(vkCreateDescriptorPool(device, &ci, nullptr, &pool), "vkCreateDescriptorPool");
			}
			~Batch() { vkDestroyDescriptorPool(device, pool, nullptr); }

			VkDescriptorSet Allocate(VkDescriptorSetLayout layout)
			{
				if (trace::enabled) ++trace::counts.sets;
				VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
				alloc.descriptorPool = pool;
				alloc.descriptorSetCount = 1;
				alloc.pSetLayouts = &layout;
				VkDescriptorSet set{};
				Check(vkAllocateDescriptorSets(device, &alloc, &set), "vkAllocateDescriptorSets");
				return set;
			}

			// The view and object blocks each have a fixed size, so one set serves the whole batch.
			VkDescriptorSet Block(VkDescriptorSet& set, uint32_t range)
			{
				if (set) return set;
				auto created = Allocate(Layouts().block);
				VkDescriptorBufferInfo buffer{data.buffer, 0, range};
				VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, created, 0, 0, 1,
					VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, nullptr, &buffer, nullptr};
				vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
				set = created;
				return set;
			}
		};
		std::array<std::vector<std::unique_ptr<Batch>>, framesInFlight> frameBatches;
		void ResetDraws()
		{
			for (auto& b : frameBatches[slot])
			{
				if (!b->writes) break;
				Check(vkResetDescriptorPool(device, b->pool, 0), "vkResetDescriptorPool");
				b->sets.clear();
				b->view = b->object = nullptr;
				b->used = b->writes = 0;
			}
		}

		// All host writes precede the submission. A single flush per used buffer is
		// sufficient even when the allocator selects non-coherent memory.
		void FlushDraws()
		{
			for (auto& b : frameBatches[slot])
			{
				if (!b->writes) break;
				if (b->used) Check(vmaFlushAllocation(allocator, b->data.memory, 0, b->used), "vmaFlushAllocation");
			}
		}

		struct Slice
		{
			Batch* batch;
			uint32_t offset;
		};

		// Copy one block into the uniform memory of this frame. The dynamic offset selects it later.
		Slice Write(const void* data, uint32_t bytes)
		{
			if (trace::enabled) trace::counts.uniformBytes += bytes;
			auto& batches = frameBatches[slot];
			Batch* batch = nullptr;
			for (auto& b : batches)
			{
				if (trace::enabled) ++trace::counts.probes;
				if (b->sets.size() < Batch::maxSets && b->used + bytes <= Batch::capacity)
				{
					batch = b.get();
					break;
				}
			}
			if (!batch) batch = batches.emplace_back(std::make_unique<Batch>()).get();
			++batch->writes;
			const uint32_t offset = batch->used;
			if (bytes)
			{
				memcpy(static_cast<uint8_t*>(batch->data.mapped) + offset, data, bytes);
				const auto align = uint32_t(properties.limits.minUniformBufferOffsetAlignment);
				batch->used += (bytes + align - 1) & ~(align - 1);
			}
			return {batch, offset};
		}

		// Textures and layout identify the immutable set for this frame slot and uniform buffer.
		VkDescriptorSet MaterialSet(Batch& batch, const Pipeline& p, const std::vector<TextureBinding>& textures)
		{
			Batch::Images views{};
			for (size_t i = 0; i < p.textures.size(); ++i)
			{
				const auto binding = i < textures.size() ? textures[i] : TextureBinding{};
				auto texture = Sample(binding.texture);
				views[i] = {binding.linear ? texture->color.view : texture->color.shaded, texture->sampler};
			}
			const auto key = std::make_pair(p.materialLayout, views);
			if (auto it = batch.sets.find(key); it != batch.sets.end())
			{
				if (trace::enabled) ++trace::counts.hits;
				return it->second;
			}
			auto set = batch.Allocate(p.materialLayout);
			VkDescriptorBufferInfo buffer{batch.data.buffer, 0, p.bytes};
			VkDescriptorImageInfo images[maxTextures]{};
			std::vector<VkWriteDescriptorSet> writes;
			auto add = [&](uint32_t binding, VkDescriptorType type, const VkDescriptorImageInfo* image, const VkDescriptorBufferInfo* block)
			{
				writes.push_back({VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, 1, type, image, block, nullptr});
			};
			if (p.bytes) add(materialBlockBinding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, nullptr, &buffer);
			for (size_t i = 0; i < p.textures.size(); ++i)
			{
				images[i] = {views[i].second, views[i].first, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
				add(p.textures[i].binding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &images[i], nullptr);
				if (p.textures[i].sampler != unused) add(p.textures[i].sampler, VK_DESCRIPTOR_TYPE_SAMPLER, &images[i], nullptr);
			}
			vkUpdateDescriptorSets(device, uint32_t(writes.size()), writes.data(), 0, nullptr);
			batch.sets.emplace(key, set);
			return set;
		}
	}

	Handle CreateProgram(const Program& program)
	{
		auto pipeline = std::make_unique<Pipeline>();
		pipeline->Init(program);
		pipeline->Get({});
		return Store(std::move(pipeline));
	}

	namespace
	{
		DrawCounts counts;
		Texture* activeTarget;
		Handle activeHandle;
		bool viewBound;
	}

	Handle CreateTarget(int width, int height, bool nearest, bool clamp)
	{
		auto image = std::make_unique<Texture>(width, height, nearest, true);
		if (clamp) image->sampler = nearest ? nearestClamp : linearClamp;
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

	Handle CloneTarget(Handle source)
	{
		RequireOwner();
		auto* original = Find<Texture>(source);
		if (!original || !original->depth.view || activeTarget)
			throw std::runtime_error("Cannot copy an unavailable or active camera target");

		auto extent = original->extent;
		auto copy = std::make_unique<Texture>(extent.width, extent.height, false, true);
		copy->sampler = original->sampler;
		copy->blank = original->blank;
		auto record = [&](VkCommandBuffer cmd)
		{
			original->color.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
			copy->color.Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			VkImageCopy region{};
			region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
			region.extent = {extent.width, extent.height, 1};
			vkCmdCopyImage(cmd, original->color.image, original->color.layout, copy->color.image, copy->color.layout, 1, &region);
			original->color.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			copy->color.Transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		};
		if (Recording()) record(commands);
		else Upload(record);
		return Store(std::move(copy));
	}

	void BeginTarget(Handle h, bool empty)
	{
		RequireOwner();
		if (!Recording()) return;
		auto target = Find<Texture>(h);
		if (!target || !target->depth.view || activeTarget) throw std::runtime_error("Invalid render target");
		if (empty && target->blank) return;
		target->blank = true;
		activeTarget = target;
		boundPipeline = nullptr;
		boundMesh = nullptr;
		boundMaterial = {};
		viewBound = false;
		if (trace::enabled)
		{
			activeHandle = h;
			++trace::counts.targets;
			fprintf(stderr, "RENDER1 target session=%llu attempt=%llu slot=%u handle=%u extent=%ux%u\n",
				trace::session, trace::attempt, slot, h, target->extent.width, target->extent.height);
		}
		target->color.Transition(commands, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		target->depth.Transition(commands, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
		VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
		color.imageView = target->color.shaded;
		color.imageLayout = target->color.layout;
		color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		// The shaded view stores this linear value as the same mid gray as the initial clear.
		color.clearValue.color = {{0.2140411f, 0.2140411f, 0.2140411f, 1.0f}};
		auto depth = color;
		depth.imageView = target->depth.view;
		depth.imageLayout = target->depth.layout;
		depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		depth.clearValue.depthStencil = {1, 0};
		VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
		info.renderArea.extent = target->extent;
		info.layerCount = info.colorAttachmentCount = 1;
		info.pColorAttachments = &color;
		info.pDepthAttachment = &depth;
		vkCmdBeginRendering(commands, &info);
		VkViewport viewport{0, 0, float(target->extent.width), float(target->extent.height), 0, 1};
		vkCmdSetViewport(commands, 0, 1, &viewport);
		vkCmdSetScissor(commands, 0, 1, &info.renderArea);
	}

	DrawCounts Counts()
	{
		return counts;
	}

	void Viewport(int x, int y, int width, int height, const float* clearColor, bool clearDepth)
	{
		RequireOwner();
		if (!Recording() || !activeTarget) return;
		// Camera output is sampled bottom-up, screen coordinates are top-down.
		int bottom = int(activeTarget->extent.height) - y - height;
		VkRect2D area{{x, bottom}, {uint32_t(width), uint32_t(height)}};
		VkViewport viewport{float(x), float(bottom), float(width), float(height), 0, 1};
		vkCmdSetViewport(commands, 0, 1, &viewport);
		vkCmdSetScissor(commands, 0, 1, &area);
		VkClearAttachment attachments[2]{};
		uint32_t count = 0;
		if (clearColor)
		{
			auto& color = attachments[count++];
			color.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			std::copy_n(clearColor, 4, color.clearValue.color.float32);
			activeTarget->blank = false;
		}
		if (clearDepth)
		{
			auto& depth = attachments[count++];
			depth.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
			depth.clearValue.depthStencil = {1, 0};
		}
		VkClearRect rect{area, 0, 1};
		if (count) vkCmdClearAttachments(commands, count, attachments, 1, &rect);
	}

	void EndTarget()
	{
		RequireOwner();
		if (!Recording() || !activeTarget) return;
		vkCmdEndRendering(commands);
		activeTarget->color.Transition(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		flights[slot].graphicsTimes.Mark(commands, "camera", activeHandle);
		activeTarget = nullptr;
	}

	void SetView(const ViewData& view)
	{
		RequireOwner();
		if (!Recording() || !activeTarget) return;
		trace::Timer timer{trace::counts.descriptorsNs};
		auto slice = Write(&view, sizeof(view));
		auto set = slice.batch->Block(slice.batch->view, sizeof(view));
		vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, Layouts().view, 0, 1, &set, 1, &slice.offset);
		viewBound = true;
	}

	MaterialBinding BindMaterial(Handle program, const std::vector<uint8_t>& data, const std::vector<TextureBinding>& textures)
	{
		RequireOwner();
		auto p = Find<Pipeline>(program);
		if (!Recording() || !p) return {};
		trace::Timer timer{trace::counts.descriptorsNs};
		if (data.size() != p->bytes || data.size() > Batch::capacity) throw std::runtime_error("Material layout mismatch");
		MaterialBinding binding;
		binding.frame = current.serial;
		binding.program = program;
		if (!p->HasMaterial()) return binding;
		auto slice = Write(data.data(), p->bytes);
		binding.offset = slice.offset;
		binding.set = reinterpret_cast<uint64_t>(MaterialSet(*slice.batch, *p, textures));
		return binding;
	}

	bool IsBound(const MaterialBinding& binding)
	{
		return Recording() && binding.program && binding.frame == current.serial;
	}

	void Draw(Handle mesh, Handle program, const DrawOptions& options, const MaterialBinding& material, const ObjectData* object)
	{
		RequireOwner();
		if (!Recording()) return;
		auto m = Find<Mesh>(mesh);
		if (m && m->data.mapped && m->streamSlot != current.slot)
		{
			throw std::logic_error("Cannot borrow another flight's streaming mesh");
		}
		auto p = Find<Pipeline>(program);
		if (!activeTarget || !m || !p) return;
		if (!IsBound(material) || material.program != program) throw std::logic_error("Material belongs to another frame or program");
		if (p->usesView && !viewBound) throw std::logic_error("Set the view before drawing");
		if (p->usesObject && !object) throw std::logic_error("Program requires an object transform");
		activeTarget->blank = false;
		++counts.calls;
		if (!options.lines) counts.triangles += (m->indices ? m->indices : m->vertices) / 3;
		auto pipeline = p->Get(options);
		if (trace::enabled)
		{
			auto& c = trace::counts;
			++c.draws;
			if (!options.lines) c.triangles += (m->indices ? m->indices : m->vertices) / 3;
			if (boundMesh != m->data.buffer) ++c.meshBinds;
			if (boundPipeline != pipeline) ++c.pipelineBinds;
		}
		if (boundPipeline != pipeline)
		{
			vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			boundPipeline = pipeline;
			// Binding an object set with a different layout can invalidate the material set.
			if (boundMaterial.program != program) boundMaterial = {};
		}
		if (p->HasMaterial() && (boundMaterial.program != program || boundMaterial.set != material.set || boundMaterial.offset != material.offset))
		{
			auto set = reinterpret_cast<VkDescriptorSet>(material.set);
			vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, p->layout, 1, 1, &set, p->bytes ? 1 : 0, &material.offset);
			boundMaterial = material;
		}
		if (p->usesObject)
		{
			trace::Timer timer{trace::counts.descriptorsNs};
			auto slice = Write(object, sizeof(*object));
			auto set = slice.batch->Block(slice.batch->object, sizeof(*object));
			vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, p->layout, 2, 1, &set, 1, &slice.offset);
		}
		if (boundMesh != m->data.buffer)
		{
			boundMesh = m->data.buffer;
			VkDeviceSize offset = 0;
			vkCmdBindVertexBuffers(commands, 0, 1, &boundMesh, &offset);
			if (m->indices) vkCmdBindIndexBuffer(commands, boundMesh, m->indexOffset, VK_INDEX_TYPE_UINT32);
		}
		if (m->indices)
		{
			vkCmdDrawIndexed(commands, m->indices, 1, 0, 0, 0);
		}
		else vkCmdDraw(commands, m->vertices, 1, 0, 0);
	}

	static void CreateUiPool()
	{
		uiTextureLimit = Consume(Test::Fault::SmallUiPool) ? IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE : 4096;
		uiTextureCount = 0;
		// Leave room for backend-managed font textures even at the engine registration limit.
		VkDescriptorPoolSize sizes[] = {
			{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, uiTextureLimit + IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE},
			{VK_DESCRIPTOR_TYPE_SAMPLER, IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE}};
		VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
		ci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
		ci.maxSets = sizes[0].descriptorCount + sizes[1].descriptorCount;
		ci.poolSizeCount = 2;
		ci.pPoolSizes = sizes;
		VkDescriptorPool pool{};
		FailCreation(Test::Fault::UiPool, "vkCreateDescriptorPool(UI)");
		Check(vkCreateDescriptorPool(device, &ci, nullptr, &pool), "vkCreateDescriptorPool(UI)");
		uiPool = pool;
	}

	static void ReleaseUI()
	{
		if (ImGui::GetIO().BackendRendererUserData) ImGui_ImplVulkan_Shutdown();
		vkDestroyDescriptorPool(device, uiPool, nullptr);
		uiPool = nullptr;
		ImGui_ImplSDL3_Shutdown();
	}

	void InitUI()
	{
		if (!swap.Swapchain && !Rebuild()) throw std::runtime_error("No drawable window");
		if (!ImGui_ImplSDL3_InitForVulkan(window)) throw std::runtime_error(SDL_GetError());
		ImGui_ImplVulkan_InitInfo info{};
		info.ApiVersion = VK_API_VERSION_1_3;
		info.Instance = instance;
		info.PhysicalDevice = gpu;
		info.Device = device;
		info.QueueFamily = family;
		info.Queue = queue;
		info.MinImageCount = 2;
		info.ImageCount = swap.ImageCount;
		info.PipelineInfoMain.RenderPass = swap.RenderPass;
		info.CheckVkResultFn = [](VkResult r)
		{
			if (r < 0) Check(r, "ImGui Vulkan backend");
		};
		try
		{
			CreateUiPool();
			info.DescriptorPool = uiPool;
			if (!ImGui_ImplVulkan_Init(&info)) throw std::runtime_error("Vulkan UI initialization failed");
			Presentation::InstallViewportCallbacks();
			FailCreation(Test::Fault::UiBackend, "Vulkan UI backend");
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
		if (!uiReady) return;
		vkDeviceWaitIdle(device);
		uiReady = false;
		ReleaseUI();
	}

	void Shutdown()
	{
		ShutdownUI();
		if (device && vkDeviceWaitIdle(device) == VK_SUCCESS)
		{
			for (auto& f : flights)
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
		for (auto& f : flights)
		{
			f.graphicsTimes.Release();
			f.uploadTimes.Release();
		}
		ReleaseBenchmarkImages();
		Presentation::Destroy(swap);
		for (auto& f : flights)
		{
			Presentation::ReleaseSlot(f.frame, f.acquire);
		}
		for (auto& f : flights)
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
		renderOnly = false;
		current = {};
		fault = Test::Fault::None;
		swap.AttachmentDesc.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
		dirty = true;
		resources.clear();
		retiring.clear();
		skinJobs.clear();
		skinPipeline.reset();
		skinDispatches = 0;
		if (uploadPool) vkDestroyCommandPool(device, uploadPool, nullptr);
		uploadPool = nullptr;
		for (auto& list : frameBatches)
		{
			list.clear();
		}
		sharedLayouts.reset();
		if (nearestSampler) vkDestroySampler(device, nearestSampler, nullptr);
		if (linearSampler) vkDestroySampler(device, linearSampler, nullptr);
		if (nearestClamp) vkDestroySampler(device, nearestClamp, nullptr);
		if (linearClamp) vkDestroySampler(device, linearClamp, nullptr);
		nearestSampler = linearSampler = nearestClamp = linearClamp = nullptr;
		white = 0;
		MemorySnapshot("released");
		if (allocator) vmaDestroyAllocator(allocator);
		if (device) vkDestroyDevice(device, nullptr);
		if (swap.Surface) SDL_Vulkan_DestroySurface(instance, swap.Surface, nullptr);
		if (messenger)
		{
			auto release = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
			release(instance, messenger, nullptr);
		}
		if (instance) vkDestroyInstance(instance, nullptr);
		swap.Surface = nullptr;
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
	if (width <= 0 || height <= 0) return false;
	VkBool32 supported{};
	Check(vkGetPhysicalDeviceSurfaceSupportKHR(gpu, family, w.Surface, &supported), "vkGetPhysicalDeviceSurfaceSupportKHR(secondary)");
	if (!supported) throw std::runtime_error("Detached surface cannot present on the graphics queue");
	SurfaceChoice choice;
	if (auto reason = InspectSurface(gpu, *imageLimits, {uint32_t(width), uint32_t(height)}, false, choice, w.Surface))
	{
		throw std::runtime_error(reason);
	}
	if (!choice.extent.width || !choice.extent.height) return false;
	if (choice.format.format != swap.SurfaceFormat.format)
	{
		throw std::runtime_error("Detached surface format is incompatible with the UI pipeline");
	}
	BuildSurface(w, choice, true);
	return true;
}
