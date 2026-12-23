#include "Graphics.h"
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

namespace Graphics {
namespace {
namespace trace = RenderTrace;
Test::Fault fault{};
bool consume(Test::Fault point)
{
    if (fault != point) return false;
    fault = Test::Fault::None;
    return true;
}
void check(VkResult result, const char* operation)
{
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + " failed with VkResult " + std::to_string(result)
            + " (session " + std::to_string(trace::session) + ", attempt " + std::to_string(trace::attempt) + ")");
}

void failCreation(Test::Fault point, const char* operation)
{
    if (consume(point)) check(VK_ERROR_OUT_OF_HOST_MEMORY, operation);
}

std::atomic<int> errors{};
bool validationActive;
Frame current;
uint64_t serial;
SDL_ThreadID ownerThread;
void requireOwner()
{
    if (SDL_GetCurrentThreadID() != ownerThread)
        throw std::logic_error("Graphics frame accessed from another thread");
}
uint32_t timestampBits;
uint64_t presented;
VKAPI_ATTR VkBool32 VKAPI_CALL report(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT* data, void*)
{
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ++errors;
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT ||
        (type & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT) ||
        (data->pMessage && strstr(data->pMessage, "Validation Layer")))
        fprintf(stderr, "Vulkan session=%llu %s\n", trace::session, data->pMessage);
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
VmaAllocator allocator;
VkSampler nearestSampler, linearSampler;
uint64_t uiGeneration;
VkDescriptorPool uiPool{};
uint32_t uiTextureCount{}, uiTextureLimit{};
ImGui_ImplVulkanH_Window swap;
bool supportsDouble, supportsLines, playerOutput, maintenance;
bool hasExtension(const std::vector<VkExtensionProperties>& list, const char* name)
{
    return std::any_of(list.begin(),list.end(),[&](auto& e){return !strcmp(e.extensionName,name);});
}
void blitGame(Handle target);

constexpr VkFormat colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat depthFormat = VK_FORMAT_D32_SFLOAT;
constexpr VkImageUsageFlags sampledUsage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
    VK_IMAGE_USAGE_SAMPLED_BIT;
constexpr VkImageUsageFlags targetUsage = sampledUsage | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

struct ImageLimits {
    VkImageFormatProperties sampled{}, target{}, depth{};
    VkExtent2D framebuffer{};
};
std::unique_ptr<const ImageLimits> imageLimits;

bool fits(VkExtent2D size, VkExtent2D maximum)
{
    return size.width && size.height && size.width <= maximum.width && size.height <= maximum.height;
}

bool fits(VkExtent2D size, const VkImageFormatProperties& image)
{
    return fits(size, VkExtent2D{image.maxExtent.width, image.maxExtent.height}) &&
        uint64_t(size.width) * size.height <= image.maxResourceSize / 4;
}

bool imageSupport(VkPhysicalDevice candidate, VkFormat format, VkImageUsageFlags usage, VkImageFormatProperties& limits)
{
    auto result = vkGetPhysicalDeviceImageFormatProperties(candidate, format, VK_IMAGE_TYPE_2D,
        VK_IMAGE_TILING_OPTIMAL, usage, 0, &limits);
    if (result == VK_ERROR_FORMAT_NOT_SUPPORTED) return false;
    check(result, "vkGetPhysicalDeviceImageFormatProperties");
    return (limits.sampleCounts & VK_SAMPLE_COUNT_1_BIT) != 0;
}

const char* inspectImages(VkPhysicalDevice candidate, const VkPhysicalDeviceLimits& limits, ImageLimits& out)
{
    if (limits.maxSamplerAllocationCount < 2 + IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE ||
        fault == Test::Fault::LowSamplers) return "insufficient engine and UI sampler capacity";
    VkFormatProperties format{};
    vkGetPhysicalDeviceFormatProperties(candidate, colorFormat, &format);
    const VkFormatFeatureFlags flags = VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | (playerOutput ? VK_FORMAT_FEATURE_BLIT_SRC_BIT : 0);
    if (fault == Test::Fault::NoFilter || (format.optimalTilingFeatures & flags) != flags ||
        !imageSupport(candidate, colorFormat, sampledUsage, out.sampled) ||
        !imageSupport(candidate, colorFormat, targetUsage, out.target)) return "RGBA8 sampling, target or blit support";
    if (fault == Test::Fault::NoDepth ||
        !imageSupport(candidate, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, out.depth))
        return "D32_SFLOAT depth attachment unsupported";
    auto bound = uint32_t(limits.viewportBoundsRange[1]);
    out.framebuffer = {
        std::min({limits.maxFramebufferWidth, limits.maxViewportDimensions[0], limits.maxImageDimension2D, bound}),
        std::min({limits.maxFramebufferHeight, limits.maxViewportDimensions[1], limits.maxImageDimension2D, bound})};
    if (fault == Test::Fault::SmallViewport) out.framebuffer = {1,1};
    return nullptr;
}

template<class T, class Query>
std::vector<T> enumerate(const char* operation, Query query)
{
    for (int attempt = 0; attempt < 4; ++attempt) {
        uint32_t count = 0;
        auto result = query(&count, nullptr);
        if (result == VK_INCOMPLETE) continue;
        check(result, operation);
        if (!count) return {};
        if (count > 65536) throw std::runtime_error(std::string(operation) + " count exceeds supported limit");
        std::vector<T> values(count);
        result = query(&count, values.data());
        if (result == VK_INCOMPLETE) continue;
        check(result, operation);
        values.resize(count);
        return values;
    }
    throw std::runtime_error(std::string(operation) + " repeatedly returned VK_INCOMPLETE");
}

struct SurfaceChoice {
    VkSurfaceCapabilitiesKHR caps{};
    VkSurfaceFormatKHR format{};
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    VkExtent2D extent{};
    uint32_t count{};
};

const char* inspectSurface(VkPhysicalDevice candidate, const ImageLimits& limits, VkExtent2D requested,
    bool sync, SurfaceChoice& choice, VkSurfaceKHR surface = swap.Surface)
{
    auto& caps=choice.caps;
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(candidate, surface, &caps),
        "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    if (fault == Test::Fault::NoUsage) caps.supportedUsageFlags = 0;
    if (fault == Test::Fault::NoAlpha) caps.supportedCompositeAlpha = 0;
    if (fault == Test::Fault::OneImage) caps.maxImageCount = 1;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (playerOutput) usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if ((caps.supportedUsageFlags & usage) != usage) return "surface image usage unsupported";
    if (!(caps.supportedCompositeAlpha & (VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR | VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR)))
        return "surface composite alpha unsupported";
    choice.extent = caps.currentExtent;
    if (choice.extent.width == UINT32_MAX) {
        choice.extent.width = std::clamp(requested.width, caps.minImageExtent.width, caps.maxImageExtent.width);
        choice.extent.height = std::clamp(requested.height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    const bool visible = choice.extent.width && choice.extent.height;
    if (visible && !fits(choice.extent, limits.framebuffer)) return "surface exceeds framebuffer or viewport limits";
    if (visible && playerOutput && (!fits(choice.extent, limits.target) || !fits(choice.extent, limits.depth)))
        return "surface exceeds game target or depth limits";

    auto modes = enumerate<VkPresentModeKHR>("vkGetPhysicalDeviceSurfacePresentModesKHR",
        [&](auto count, auto data) { return vkGetPhysicalDeviceSurfacePresentModesKHR(candidate, surface, count, data); });
    auto supports = [&](VkPresentModeKHR mode) { return std::find(modes.begin(), modes.end(), mode) != modes.end(); };
    if (!supports(VK_PRESENT_MODE_FIFO_KHR)) return "surface missing FIFO present mode";
    if (!sync) {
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

    auto formats = enumerate<VkSurfaceFormatKHR>("vkGetPhysicalDeviceSurfaceFormatsKHR",
        [&](auto count, auto data) { return vkGetPhysicalDeviceSurfaceFormatsKHR(candidate, surface, count, data); });
    if (formats.empty() || fault == Test::Fault::NoFormats) return "empty surface format list";
    for (auto wanted : {VK_FORMAT_B8G8R8A8_UNORM, colorFormat, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB}) {
        for (auto pair : formats) {
            if (pair.format != wanted || pair.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) continue;
            VkFormatProperties info{};
            vkGetPhysicalDeviceFormatProperties(candidate, wanted, &info);
            if (!(info.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)) continue;
            if (playerOutput && (!(info.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) ||
                fault == Test::Fault::NoBlit)) continue;
            VkImageFormatProperties image{};
            if (!imageSupport(candidate, wanted, usage, image) || (visible && !fits(choice.extent, image))) continue;
            choice.format = pair;
            return nullptr;
        }
    }
    return playerOutput ? "no compatible surface for player blit" : "no compatible UI surface format";
}

void chooseDevice()
{
    auto devices = enumerate<VkPhysicalDevice>("vkEnumeratePhysicalDevices",
        [&](auto count, auto data) { return vkEnumeratePhysicalDevices(instance, count, data); });
    int w = 0, h = 0;
    if (!SDL_GetWindowSizeInPixels(window, &w, &h)) throw std::runtime_error(SDL_GetError());
    std::string rejected;
    int best = -1;
    for (auto candidate : devices) {
        VkPhysicalDeviceProperties info{};
        vkGetPhysicalDeviceProperties(candidate, &info);
        auto reject = [&](const char* reason) {
            rejected += std::string("\n") + info.deviceName + " - " + reason;
            if (trace::enabled || validationActive)
                fprintf(stderr, "RENDER1 reject gpu=\"%s\" player=%d reason=\"%s\"\n",info.deviceName,playerOutput,reason);
        };
        if (fault == Test::Fault::OldApi || info.apiVersion < VK_API_VERSION_1_3) { reject("Vulkan 1.3 required"); continue; }
        VkPhysicalDeviceVulkan13Features features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features};
        vkGetPhysicalDeviceFeatures2(candidate, &caps);
        if (!features.dynamicRendering || fault == Test::Fault::NoDynamic) { reject("dynamic rendering unavailable"); continue; }
        auto extensions = enumerate<VkExtensionProperties>("vkEnumerateDeviceExtensionProperties",
            [&](auto count, auto data) { return vkEnumerateDeviceExtensionProperties(candidate, nullptr, count, data); });
        if (std::none_of(extensions.begin(), extensions.end(), [](const auto& e) {
            return !strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        })) { reject("VK_KHR_swapchain unavailable"); continue; }
        uint32_t n = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &n, nullptr);
        std::vector<VkQueueFamilyProperties> families(n);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &n, families.data());
        uint32_t i = 0;
        for (; i < n; ++i) {
            if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !families[i].queueCount) continue;
            VkBool32 present = false;
            check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, swap.Surface, &present), "vkGetPhysicalDeviceSurfaceSupportKHR");
            if (present && fault != Test::Fault::NoPresent) break;
        }
        if (i == n) { reject("no graphics queue with presentation support"); continue; }
        ImageLimits images;
        SurfaceChoice surface;
        if (auto reason = inspectImages(candidate, info.limits, images)) { reject(reason); continue; }
        if (auto reason = inspectSurface(candidate, images, {uint32_t(w),uint32_t(h)}, true, surface)) {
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
        timestampBits = families[i].timestampValidBits;
        supportsDouble = caps.features.shaderFloat64;
        supportsLines = caps.features.fillModeNonSolid;
    }
    if (best < 0) throw std::runtime_error("No compatible Vulkan graphics device" + rejected);
}
}

int validationErrors() { return errors.load(); }
bool Test::take(Fault point) { return consume(point); }
void Test::inject(Test::Fault point) { fault = point; }
bool validationEnabled() { return validationActive; }
std::string deviceName() { return properties.deviceName; }
std::string apiVersion()
{
    auto v = properties.apiVersion;
    return std::to_string(VK_API_VERSION_MAJOR(v)) + "." + std::to_string(VK_API_VERSION_MINOR(v))
        + "." + std::to_string(VK_API_VERSION_PATCH(v));
}

void initialize(SDL_Window* native, bool validation, bool player)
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
    auto available=enumerate<VkExtensionProperties>("vkEnumerateInstanceExtensionProperties",
        [](auto count, auto data){return vkEnumerateInstanceExtensionProperties(nullptr,count,data);});
    maintenance=hasExtension(available,VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME) &&
        hasExtension(available,VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME) && fault!=Test::Fault::Baseline;
    if (maintenance) {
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
    if (validation) {
        debug.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        debug.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
        debug.pfnUserCallback = report;
        ci.pNext = &debug;
        ci.enabledLayerCount = 1;
        ci.ppEnabledLayerNames = &layer;
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
    ci.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    ci.ppEnabledExtensionNames = extensions.data();
    failCreation(Test::Fault::Instance, "vkCreateInstance");
    VkInstance createdInstance{};
    auto result = vkCreateInstance(&ci, nullptr, &createdInstance);
    if (result == VK_ERROR_LAYER_NOT_PRESENT && validation)
        throw std::runtime_error("Install the Vulkan SDK validation layers or set VK_LAYER_PATH to the SDK Bin directory");
    check(result, "vkCreateInstance");
    instance = createdInstance;
    if (validation) {
        debug.messageSeverity &= ~VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
        auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance,"vkCreateDebugUtilsMessengerEXT"));
        if (!create) throw std::runtime_error("Missing debug utils extension");
        failCreation(Test::Fault::Messenger, "vkCreateDebugUtilsMessengerEXT");
        VkDebugUtilsMessengerEXT createdMessenger{};
        check(create(instance, &debug, nullptr, &createdMessenger), "vkCreateDebugUtilsMessengerEXT");
        messenger = createdMessenger;
        validationActive = true;
    }
    failCreation(Test::Fault::Surface, "SDL_Vulkan_CreateSurface");
    VkSurfaceKHR createdSurface{};
    if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &createdSurface))
        throw std::runtime_error(SDL_GetError());
    swap.Surface = createdSurface;
    chooseDevice();
    float priority = 1;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = family;
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    VkPhysicalDeviceVulkan13Features features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    features.dynamicRendering = true;
    VkPhysicalDeviceFeatures enabled{};
    enabled.shaderFloat64 = supportsDouble;
    enabled.fillModeNonSolid = supportsLines;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features};
    const char* deviceExtensions[]={VK_KHR_SWAPCHAIN_EXTENSION_NAME,VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME};
    VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR completion{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR};
    if (maintenance) {
        auto list=enumerate<VkExtensionProperties>("vkEnumerateDeviceExtensionProperties",
            [](auto count, auto data){return vkEnumerateDeviceExtensionProperties(gpu,nullptr,count,data);});
        maintenance=hasExtension(list,deviceExtensions[1]);
        if (maintenance) {
            VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&completion};
            vkGetPhysicalDeviceFeatures2(gpu,&caps);
            maintenance=completion.swapchainMaintenance1;
            if (maintenance) features.pNext=&completion;
        }
    }
    dc.enabledExtensionCount=maintenance?2:1;
    dc.ppEnabledExtensionNames=deviceExtensions;
    dc.queueCreateInfoCount = 1;
    dc.pQueueCreateInfos = &q;
    dc.pEnabledFeatures = &enabled;
    failCreation(Test::Fault::Device, "vkCreateDevice");
    VkDevice createdDevice{};
    check(vkCreateDevice(gpu, &dc, nullptr, &createdDevice), "vkCreateDevice");
    device = createdDevice;
    Presentation::configure(device,family,maintenance);
    vkGetDeviceQueue(device, family, 0, &queue);
    VmaAllocatorCreateInfo ac{};
    ac.vulkanApiVersion = app.apiVersion;
    ac.instance = instance;
    ac.physicalDevice = gpu;
    ac.device = device;
    failCreation(Test::Fault::Allocator, "vmaCreateAllocator");
    VmaAllocator createdAllocator{};
    check(vmaCreateAllocator(&ac, &createdAllocator), "vmaCreateAllocator");
    allocator = createdAllocator;
    // The device check reserves two more samplers for ImGui.
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.minFilter = sampler.magFilter = VK_FILTER_NEAREST;
    failCreation(Test::Fault::NearestSampler, "vkCreateSampler(nearest)");
    VkSampler createdSampler{};
    check(vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(nearest)");
    nearestSampler = createdSampler;
    sampler.minFilter = sampler.magFilter = VK_FILTER_LINEAR;
    check(consume(Test::Fault::LinearSampler) ? VK_ERROR_OUT_OF_HOST_MEMORY :
        vkCreateSampler(device, &sampler, nullptr, &createdSampler), "vkCreateSampler(linear)");
    linearSampler = createdSampler;
    if (validation || trace::enabled)
        fprintf(stderr, "RENDER1 device session=%llu player=%d layer=%s debug_utils=%d gpu=\"%s\" api=%s "
            "driver=%u family=%u dynamic_rendering=1 float64=%d wireframe=%d timestamp_bits=%u period_ns=%g "
            "max_image=%u max_samplers=%u engine_samplers=2 max_ubo=%u alignment=%llu\n", trace::session, player,
            validationActive ? layer : "off", messenger != nullptr, properties.deviceName, apiVersion().c_str(),
            properties.driverVersion, family, supportsDouble, supportsLines, timestampBits,
            properties.limits.timestampPeriod, properties.limits.maxImageDimension2D,
            properties.limits.maxSamplerAllocationCount, properties.limits.maxUniformBufferRange,
            (unsigned long long)properties.limits.minUniformBufferOffsetAlignment);
}

namespace {
bool dirty = true, vsync = true;
bool uiReady;
bool renderOnly;
VkFramebuffer benchmarkFramebuffer(uint32_t index);
void releaseBenchmarkImages();

struct Resource {
    virtual ~Resource() = default;
};

// Each pool moves with the submission that used it. No query waits on the render path.
struct Timestamps {
    static constexpr uint32_t capacity = 32;
    VkQueryPool pool{};
    uint32_t used{};
    unsigned long long attempt{};
    struct Mark { const char* name; Handle target; } marks[capacity]{};

    void begin(VkCommandBuffer cmd)
    {
        if (!trace::enabled || !timestampBits) return;
        if (!pool) {
            VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            info.queryType = VK_QUERY_TYPE_TIMESTAMP;
            info.queryCount = capacity;
            check(vkCreateQueryPool(device, &info, nullptr, &pool), "vkCreateQueryPool");
        }
        used = 0;
        vkCmdResetQueryPool(cmd, pool, 0, capacity);
    }

    void mark(VkCommandBuffer cmd, const char* name, Handle target = 0)
    {
        if (!pool || used == capacity) return;
        marks[used] = {name, target};
        vkCmdWriteTimestamp(cmd, used ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            pool, used);
        ++used;
    }

    void collect()
    {
        if (!used) return;
        uint64_t ticks[capacity]{};
        auto result = vkGetQueryPoolResults(device, pool, 0, used, sizeof(ticks), ticks, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
        if (result == VK_SUCCESS) {
            const uint64_t mask = UINT64_MAX >> (64 - timestampBits);
            for (uint32_t i = 1; i < used; ++i)
                fprintf(stderr, "RENDER1 gpu session=%llu attempt=%llu op=%s target=%u elapsed_ns=%.0f\n",
                    trace::session, attempt, marks[i].name, marks[i].target,
                    double((ticks[i] - ticks[i-1]) & mask) * properties.limits.timestampPeriod);
        } else {
            fprintf(stderr, "RENDER1 vkGetQueryPoolResults result=%d attempt=%llu\n", result, attempt);
        }
        used = 0;
    }

    void release()
    {
        if (pool) vkDestroyQueryPool(device, pool, nullptr);
        pool = nullptr;
        used = 0;
    }
};
Timestamps transferTimes;
struct Flight {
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
void resetDraws();
void flushDraws();
VkPipeline boundPipeline;
VkBuffer boundMesh;

void memorySnapshot(const char* event)
{
    if (!trace::enabled || !allocator) return;
    VmaTotalStatistics stats{};
    vmaCalculateStatistics(allocator, &stats);
    auto& total = stats.total.statistics;
    fprintf(stderr, "RENDER1 memory session=%llu attempt=%llu event=%s allocations=%u bytes=%llu blocks=%llu "
        "pending=%zu retired0=%zu retired1=%zu\n", trace::session, trace::attempt, event,
        total.allocationCount, (unsigned long long)total.allocationBytes, (unsigned long long)total.blockBytes,
        retiring.size(), flights[0].retired.size(), flights[1].retired.size());
}

// A frame fence covers draw data, staging buffers and resources last used in
// this submission, including any secondary viewports submitted on the queue.
void waitFor(Flight& flight)
{
    if (flight.awaitingTail) throw std::logic_error("Incomplete detached submission requires shutdown");
    if (!flight.pending) return;
    {
        trace::Timer timer{trace::counts.waitNs};
        check(vkWaitForFences(device, 1, &flight.pending, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    }
    flight.pending = nullptr;
    flight.graphicsTimes.collect();
    flight.uploadTimes.collect();
    if (flight.transfers) {
        vkFreeCommandBuffers(device, uploadPool, 1, &flight.transfers);
        flight.transfers = nullptr;
    }
    flight.retired.clear();
}

bool drawable(int& w, int& h)
{
    return SDL_GetWindowSizeInPixels(window, &w, &h) && w > 0 && h > 0 &&
        !(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED);
}

void drainSkippedWork();

void buildSurface(Presentation::Window& w, const SurfaceChoice& choice, bool secondary)
{
    const auto& caps=choice.caps;
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface=w.Surface;
    ci.minImageCount=choice.count;
    ci.imageFormat=choice.format.format;
    ci.imageColorSpace=choice.format.colorSpace;
    ci.imageExtent=choice.extent;
    ci.imageArrayLayers=1;
    ci.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (playerOutput) ci.imageUsage|=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.preTransform=(caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)?
        VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR:caps.currentTransform;
    ci.compositeAlpha=(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)?
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR:VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    ci.presentMode=choice.mode;
    ci.clipped=VK_TRUE;
    Presentation::replace(w,ci,secondary);
    w.SurfaceFormat=choice.format;
    w.PresentMode=choice.mode;
}

bool rebuild()
{
    int w, h;
    if (!drawable(w, h)) return false;
    SurfaceChoice choice;
    if (auto reason = inspectSurface(gpu, *imageLimits, {uint32_t(w),uint32_t(h)}, vsync, choice))
        throw std::runtime_error(reason);
    if (!choice.extent.width || !choice.extent.height) return false;
    if (uiReady && swap.SurfaceFormat.format != choice.format.format)
        throw std::runtime_error("Surface format changed. Restart to recreate the UI pipeline.");
    finishFrames();
    for (auto& f : flights)
        if (!f.frame.CommandPool) Presentation::createSlot(f.frame,f.acquire);
    if (renderOnly) {
        releaseBenchmarkImages();
        swap.AttachmentDesc.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    buildSurface(swap,choice,false);
    ++trace::generation;
    if (trace::enabled)
        fprintf(stderr, "RENDER1 swap session=%llu generation=%llu extent=%dx%d format=%d mode=%d images=%u\n",
            trace::session, trace::generation, swap.Width, swap.Height, swap.SurfaceFormat.format, swap.PresentMode, swap.ImageCount);
    dirty = false;
    return true;
}
}

void setRenderBenchmark() { renderOnly = true; }
void finishFrames() { for (auto& flight : flights) waitFor(flight); }
void resize() { dirty = true; }
void setVsync(bool on) { if (on != vsync) { vsync = on; resize(); } }
uint64_t frameCount() { return presented; }
uint32_t frameSlot() { return slot; }

bool recording() { return current.recording() && commands != nullptr; }

Frame beginFrame()
{
    requireOwner();
    if (current.status != FrameStatus::Idle)
        throw std::logic_error("Previous frame not completed");
    // Exceptions after acquire or reset leave the session terminal until shutdown.
    current = {FrameStatus::Fatal, framesInFlight, ++serial};
    ++trace::attempt;
    auto skip = [](const char* reason) {
        if (trace::enabled) fprintf(stderr, "RENDER1 skip session=%llu attempt=%llu reason=%s next_slot=%u\n",
            trace::session, trace::attempt, reason, nextSlot);
        current.status = FrameStatus::Skipped;
        return current;
    };
    int w, h;
    if (consume(Test::Fault::NoDrawable) || !drawable(w, h) || (dirty && !rebuild()))
        return skip("drawable");
    // Command pools and acquire semaphores rotate by CPU slot. Only the
    // framebuffer and the presentation semaphore follow the acquired image.
    waitFor(flights[nextSlot]);
    if (renderOnly) {
        swap.FrameIndex = nextSlot;
    } else {
        auto acquire = flights[nextSlot].acquire;
        trace::Timer timer{trace::counts.acquireNs};
        auto result = consume(Test::Fault::AcquireOutOfDate) ? VK_ERROR_OUT_OF_DATE_KHR :
            consume(Test::Fault::AcquireLost) ? VK_ERROR_SURFACE_LOST_KHR :
            consume(Test::Fault::AcquireTimeout) ? VK_TIMEOUT :
            Presentation::acquire(swap,acquire);
        // A suboptimal acquisition still supplies a real image and signaled semaphore.
        if (result == VK_SUCCESS && consume(Test::Fault::AcquireSuboptimal)) result = VK_SUBOPTIMAL_KHR;
        if (result == VK_TIMEOUT || result == VK_NOT_READY) return skip("timeout");
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            resize();
            return skip("out_of_date");
        }
        if (result == VK_SUBOPTIMAL_KHR) resize(); else check(result, "vkAcquireNextImageKHR");
    }
    slot = nextSlot;
    boundPipeline = nullptr;
    boundMesh = nullptr;
    resetDraws();
    auto& frame = flights[slot].frame;
    check(vkResetCommandPool(device, frame.CommandPool, 0), "vkResetCommandPool");
    commands = frame.CommandBuffer;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer");
    auto& times = flights[slot].graphicsTimes;
    times.begin(commands);
    times.mark(commands, "start");
    current = {renderOnly ? FrameStatus::Offscreen : FrameStatus::Ready, slot, serial};
    return current;
}

void present(Frame token, ImDrawData* data, Handle gameTarget)
{
    requireOwner();
    if (token.serial != current.serial || token.status != current.status || token.slot != current.slot ||
        (!recording() && token.status != FrameStatus::Skipped))
        throw std::logic_error("Invalid or expired frame token");
    current.status = FrameStatus::Fatal;
    const bool platforms = data && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable);
    if (token.status == FrameStatus::Skipped) {
        if (platforms) ImGui::UpdatePlatformWindows();
        drainSkippedWork();
        if (trace::enabled) {
            const auto& c = trace::counts;
            fprintf(stderr, "RENDER1 skipped session=%llu attempt=%llu streams=%u draws=%u uploads=%u "
                "upload_bytes=%llu wait_ns=%llu acquire_ns=%llu\n", trace::session,trace::attempt,c.streamWrites,
                c.draws,c.uploads,c.uploadBytes,c.waitNs,c.acquireNs);
            trace::counts = {};
        }
        current = {};
        return;
    }

    auto& flight = flights[slot];
    auto& frame = flights[slot].frame;
    const bool blit = playerOutput && !data;
    if (blit) {
        blitGame(gameTarget);
    } else {
        VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        pass.renderPass = swap.RenderPass;
        pass.framebuffer = renderOnly ? benchmarkFramebuffer(slot) : swap.Frames[swap.FrameIndex].Framebuffer;
        pass.renderArea.extent = {uint32_t(swap.Width), uint32_t(swap.Height)};
        pass.clearValueCount = 1;
        pass.pClearValues = &swap.ClearValue;
        vkCmdBeginRenderPass(commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
        if (data) ImGui_ImplVulkan_RenderDrawData(data, commands);
        vkCmdEndRenderPass(commands);
    }
    flight.graphicsTimes.mark(commands, blit ? "blit" : "ui");
    check(vkEndCommandBuffer(commands), "vkEndCommandBuffer");
    flushDraws();

    if (platforms) ImGui::UpdatePlatformWindows();
    const bool detached = platforms && ImGui::GetPlatformIO().Viewports.Size > 1;
    const bool tailFence = detached || fault == Test::Fault::Tail;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    VkPipelineStageFlags stage = blit ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (!renderOnly) {
        submit.pWaitDstStageMask = &stage;
        submit.waitSemaphoreCount = submit.signalSemaphoreCount = 1;
        submit.pWaitSemaphores = &flights[slot].acquire;
        submit.pSignalSemaphores = &swap.FrameSemaphores[swap.FrameIndex].RenderCompleteSemaphore;
    }
    // Upload barriers in the first command buffer make new assets visible to
    // this frame. Keep the staging allocations alive until the same fence.
    VkCommandBuffer buffers[]{uploads, commands};
    if (uploads) {
        transferTimes.mark(uploads, "uploads");
        check(vkEndCommandBuffer(uploads), "vkEndCommandBuffer");
    }
    submit.commandBufferCount = uploads ? 2 : 1;
    submit.pCommandBuffers = uploads ? buffers : &buffers[1];
    check(vkResetFences(device, 1, &frame.Fence), "vkResetFences");
    {
        trace::Timer timer{trace::counts.submitNs};
        check(consume(Test::Fault::DeviceLost) ? VK_ERROR_DEVICE_LOST :
            consume(Test::Fault::Submit) ? VK_ERROR_OUT_OF_HOST_MEMORY :
            vkQueueSubmit(queue, 1, &submit, tailFence ? VK_NULL_HANDLE : frame.Fence), "vkQueueSubmit");
    }
    flight.awaitingTail = tailFence;
    if (!tailFence) flight.pending = frame.Fence;
    flight.retired.swap(retiring);
    if (trace::enabled) {
        if (uploads) std::swap(transferTimes, flight.uploadTimes);
        flight.graphicsTimes.attempt = flight.uploadTimes.attempt = trace::attempt;
    }
    flight.transfers = uploads;
    uploads = commands = nullptr;

    VkResult presentResult = VK_SUCCESS;
    if (renderOnly) {
        ++presented;
    } else {
        VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        info.waitSemaphoreCount = info.swapchainCount = 1;
        info.pWaitSemaphores = submit.pSignalSemaphores;
        info.pSwapchains = &swap.Swapchain;
        info.pImageIndices = &swap.FrameIndex;
        trace::Timer timer{trace::counts.presentNs};
        auto result = Presentation::present(swap,queue,info);
        // Keep the real semaphore wait and presentation lifetime for simulated results.
        if (result == VK_SUCCESS) {
            if (consume(Test::Fault::PresentOutOfDate)) result = VK_ERROR_OUT_OF_DATE_KHR;
            else if (consume(Test::Fault::PresentSuboptimal)) result = VK_SUBOPTIMAL_KHR;
            else if (consume(Test::Fault::PresentLost)) result = VK_ERROR_SURFACE_LOST_KHR;
        }
        presentResult = result;
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) resize();
        else check(result, "vkQueuePresentKHR");
        if (result != VK_ERROR_OUT_OF_DATE_KHR) ++presented;
    }
    if (tailFence) {
        if (detached) ImGui::RenderPlatformWindowsDefault();
        // Fence the tail of the same queue, including the detached windows.
        check(consume(Test::Fault::Tail) ? VK_ERROR_OUT_OF_HOST_MEMORY :
            vkQueueSubmit(queue, 0, nullptr, frame.Fence), "vkQueueSubmit(tail)");
        flight.pending = frame.Fence;
        flight.awaitingTail = false;
    }
    nextSlot = (slot + 1) % framesInFlight;
    current = {};
    if (trace::enabled) {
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
        if (trace::attempt == 1 || trace::attempt % 60 == 0) memorySnapshot("submit");
    }
}

namespace {
std::unordered_map<Handle, std::unique_ptr<Resource>> resources;
Handle nextHandle = 1;

template<class T> T* find(Handle h)
{
    auto it = resources.find(h);
    return it != resources.end() ? dynamic_cast<T*>(it->second.get()) : nullptr;
}

Handle store(std::unique_ptr<Resource> resource)
{
    auto h = nextHandle++;
    resources.emplace(h, std::move(resource));
    return h;
}

struct Buffer : Resource {
    enum class Access { Device, Write, Read };
    VkBuffer buffer{};
    VmaAllocation memory{};
    void* mapped{};
    Buffer() = default;
    Buffer(const Buffer&) = delete;
    ~Buffer() { if (buffer) vmaDestroyBuffer(allocator, buffer, memory); }

    void create(VkDeviceSize bytes, VkBufferUsageFlags usage, Access access)
    {
        const bool host = access != Access::Device;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = bytes;
        info.usage = usage;
        VmaAllocationCreateInfo alloc{};
        alloc.usage = host ? VMA_MEMORY_USAGE_AUTO : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        if (host) alloc.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | (access == Access::Read ?
            VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT : VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
        VmaAllocationInfo result{};
        check(vmaCreateBuffer(allocator, &info, &alloc, &buffer, &memory, &result), "vmaCreateBuffer");
        mapped = result.pMappedData;
        if (host && !mapped) throw std::runtime_error("VMA did not map the requested host buffer");
        if (trace::enabled && access == Access::Read) {
            VkMemoryPropertyFlags flags;
            vmaGetAllocationMemoryProperties(allocator, memory, &flags);
            fprintf(stderr, "RENDER1 readback session=%llu attempt=%llu bytes=%llu coherent=%d cached=%d\n",
                trace::session, trace::attempt, (unsigned long long)bytes, !!(flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT),
                !!(flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT));
        }
    }
    void write(const void* src, size_t bytes, size_t offset = 0)
    {
        memcpy(static_cast<char*>(mapped) + offset, src, bytes);
        check(vmaFlushAllocation(allocator, memory, offset, bytes), "vmaFlushAllocation");
    }
};

// Lazily build a single transfer list for all assets uploaded before present.
template<class Record> void upload(Record&& record)
{
    if (!uploadPool) {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.queueFamilyIndex = family;
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        check(vkCreateCommandPool(device, &pool, nullptr, &uploadPool), "vkCreateCommandPool");
    }
    if (!uploads) {
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = uploadPool;
        alloc.commandBufferCount = 1;
        check(vkAllocateCommandBuffers(device, &alloc, &uploads), "vkAllocateCommandBuffers");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(uploads, &begin), "vkBeginCommandBuffer");
        transferTimes.begin(uploads);
        transferTimes.mark(uploads, "start");
    }
    record(uploads);
}

// A synchronous transfer has its own completion and never resets a frame fence.
void flushTransfers(const char* operation)
{
    trace::Scope timing{operation};
    transferTimes.mark(uploads, operation);
    transferTimes.attempt = trace::attempt;
    const Frame previous = current;
    current.status = FrameStatus::Fatal;
    check(vkEndCommandBuffer(uploads), "vkEndCommandBuffer");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &uploads;
    VkFenceCreateInfo ci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence done;
    check(vkCreateFence(device, &ci, nullptr, &done), "vkCreateFence");
    auto result = consume(Test::Fault::Readback) ? VK_ERROR_OUT_OF_HOST_MEMORY : vkQueueSubmit(queue, 1, &submit, done);
    if (result != VK_SUCCESS) {
        vkDestroyFence(device, done, nullptr);
        check(result, "vkQueueSubmit(transfer)");
    }
    result = vkWaitForFences(device, 1, &done, VK_TRUE, UINT64_MAX);
    if (result != VK_SUCCESS) vkDeviceWaitIdle(device);
    vkDestroyFence(device, done, nullptr);
    check(result, "vkWaitForFences(transfer)");
    transferTimes.collect();
    vkFreeCommandBuffers(device, uploadPool, 1, &uploads);
    uploads = nullptr;
    current = previous;
}

void drainSkippedWork()
{
    if (!uploads && retiring.empty()) return;
    // Outside the steady frame path, cap accumulation at one skipped update.
    // There are no frame commands referencing these resources on a skip.
    if (uploads) flushTransfers("suspended_uploads");
    finishFrames();
    retiring.clear();
    if (trace::enabled) memorySnapshot("suspended");
}

void requireReadback()
{
    requireOwner();
    if (current.status != FrameStatus::Idle)
        throw std::logic_error("Readback requires completed frame recording");
    finishFrames();
}

void copyToHost(VkCommandBuffer cmd, VkImage image, const VkBufferImageCopy& region, Buffer& result)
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

void finishReadback(Buffer& result, void* destination, size_t bytes)
{
    flushTransfers("readback_and_pending_uploads");
    check(consume(Test::Fault::Invalidate) ? VK_ERROR_MEMORY_MAP_FAILED :
        vmaInvalidateAllocation(allocator, result.memory, 0, bytes), "vmaInvalidateAllocation");
    memcpy(destination, result.mapped, bytes);
}

struct Mesh : Resource {
    Buffer data;
    uint32_t streamSlot = framesInFlight;
    VkDeviceSize indexOffset{};
    uint32_t vertices{}, indices{};
};
}

Handle createMesh(const VertexData* vertices, size_t count, const uint32_t* indices, size_t indexCount)
{
    if (!vertices || !count) return 0;
    for (size_t i = 0; i < indexCount; ++i)
        if (!indices || indices[i] >= count) throw std::runtime_error("Mesh index out of bounds");
    auto mesh = std::make_unique<Mesh>();
    mesh->vertices = uint32_t(count);
    mesh->indices = uint32_t(indexCount);
    mesh->indexOffset = count * sizeof(VertexData);
    size_t bytes = mesh->indexOffset + indexCount * sizeof(uint32_t);
    if (trace::enabled) { ++trace::counts.uploads; trace::counts.uploadBytes += bytes; }
    auto staging = std::make_unique<Buffer>();
    failCreation(Test::Fault::UploadBuffer, "vmaCreateBuffer(upload)");
    staging->create(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Buffer::Access::Write);
    staging->write(vertices, mesh->indexOffset);
    if (indexCount) staging->write(indices, bytes - mesh->indexOffset, mesh->indexOffset);
    mesh->data.create(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
        VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Device);
    upload([&](VkCommandBuffer cmd) {
        VkBufferCopy copy{0, 0, bytes};
        vkCmdCopyBuffer(cmd, staging->buffer, mesh->data.buffer, 1, &copy);
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
            0, 1, &barrier, 0, nullptr, 0, nullptr);
    });
    retiring.push_back(std::move(staging));
    return store(std::move(mesh));
}

// Use a separate mapped mesh per frame slot. beginFrame waits for its previous use.
void streamMesh(Handle& slotMesh, const std::vector<VertexData>& vertices)
{
    requireOwner();
    if (!recording() || vertices.empty()) return;
    size_t bytes = vertices.size() * sizeof(VertexData);
    if (trace::enabled) { ++trace::counts.streamWrites; trace::counts.streamBytes += bytes; }
    auto mesh = find<Mesh>(slotMesh);
    if (mesh && mesh->data.mapped && mesh->streamSlot != current.slot)
        throw std::logic_error("Streaming mesh belongs to a different flight");
    if (!mesh || !mesh->data.mapped || mesh->indexOffset < bytes) {
        destroy(slotMesh);
        auto fresh = std::make_unique<Mesh>();
        fresh->streamSlot = current.slot;
        fresh->indexOffset = std::max<size_t>(4096, bytes + bytes / 2);
        fresh->data.create(fresh->indexOffset, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Buffer::Access::Write);
        mesh = fresh.get();
        slotMesh = store(std::move(fresh));
    }
    mesh->vertices = uint32_t(vertices.size());
    mesh->data.write(vertices.data(), bytes);
}

void destroy(Handle h)
{
    auto it = resources.find(h);
    if (it == resources.end()) return;
    retiring.emplace_back(std::move(it->second));
    resources.erase(it);
}

namespace {
Handle white;

struct Image {
    VkImage image{};
    VmaAllocation allocation{};
    VkImageView view{};
    VkImageAspectFlags aspect{};
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    ~Image()
    {
        if (view) vkDestroyImageView(device, view, nullptr);
        if (image) vmaDestroyImage(allocator, image, allocation);
    }

    void create(VkExtent2D extent, VkFormat format, VkImageUsageFlags usage)
    {
        aspect = format == depthFormat ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = format;
        ci.extent = {extent.width, extent.height, 1};
        ci.mipLevels = ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.usage = usage;
        VmaAllocationCreateInfo ac{};
        ac.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        VkImage created{};
        check(vmaCreateImage(allocator, &ci, &ac, &created, &allocation, nullptr), "vmaCreateImage");
        image=created;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = image;
        vi.format = format;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.subresourceRange = {aspect, 0, 1, 0, 1};
        if (aspect == VK_IMAGE_ASPECT_DEPTH_BIT) failCreation(Test::Fault::DepthView, "vkCreateImageView(depth)");
        VkImageView createdView{};
        check(vkCreateImageView(device, &vi, nullptr, &createdView), "vkCreateImageView");
        view=createdView;
    }

    void transition(VkCommandBuffer cmd, VkImageLayout next)
    {
        struct Access {
            VkPipelineStageFlags stage;
            VkAccessFlags access;
        };
        auto scope = [](VkImageLayout layout) -> Access {
            switch (layout) {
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

struct BenchmarkImage {
    Image color;
    VkFramebuffer framebuffer{};
    ~BenchmarkImage() { if (framebuffer) vkDestroyFramebuffer(device, framebuffer, nullptr); }
};
std::vector<std::unique_ptr<BenchmarkImage>> benchmarkImages;

VkFramebuffer benchmarkFramebuffer(uint32_t index)
{
    benchmarkImages.resize(framesInFlight);
    auto& target = benchmarkImages.at(index);
    if (!target) {
        target = std::make_unique<BenchmarkImage>();
        VkExtent2D extent{uint32_t(swap.Width), uint32_t(swap.Height)};
        target->color.create(extent, swap.SurfaceFormat.format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        info.renderPass = swap.RenderPass;
        info.attachmentCount = 1;
        info.pAttachments = &target->color.view;
        info.width = extent.width;
        info.height = extent.height;
        info.layers = 1;
        check(vkCreateFramebuffer(device, &info, nullptr, &target->framebuffer), "vkCreateFramebuffer");
    }
    return target->framebuffer;
}

void releaseBenchmarkImages()
{
    benchmarkImages.clear();
}

struct Texture : Resource {
    Image color, depth;
    VkExtent2D extent;
    VkSampler sampler{};
    VkDescriptorSet ui{};
    uint64_t registration{};
    bool blank = false;
    ~Texture() {
        if (ui && uiReady && registration == uiGeneration) {
            ImGui_ImplVulkan_RemoveTexture(ui);
            --uiTextureCount;
        }
    }
    Texture(int w, int h, bool nearest, bool target)
    {
        if (w < 1 || h < 1) throw std::runtime_error("Invalid texture extent");
        extent = {uint32_t(w), uint32_t(h)};
        if (target) {
            if (!fits(extent, imageLimits->framebuffer) || !fits(extent, imageLimits->target) ||
                !fits(extent, imageLimits->depth)) throw std::runtime_error("Unsupported render target extent");
        } else if (!fits(extent, imageLimits->sampled)) throw std::runtime_error("Unsupported texture extent");
        color.create(extent, colorFormat, target ? targetUsage : sampledUsage);
        if (target) depth.create(extent, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
        sampler = nearest ? nearestSampler : linearSampler;
    }
};

// Game cameras use the same bottom-up texture coordinates as the Game panel.
void blitGame(Handle target)
{
    auto t = find<Texture>(target);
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
    t->color.transition(commands, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkImageBlit region{};
    region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.srcOffsets[0].y = int(t->extent.height);
    region.srcOffsets[1] = {int(t->extent.width), 0, 1};
    region.dstOffsets[1] = {swap.Width, swap.Height, 1};
    vkCmdBlitImage(commands, t->color.image, t->color.layout, dst, barrier.newLayout, 1, &region, VK_FILTER_NEAREST);
    t->color.transition(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    barrier.oldLayout = barrier.newLayout;
    barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = 0;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);
}

Texture* sample(Handle h)
{
    if (auto t = find<Texture>(h)) return t;
    if (!white) {
        uint32_t pixel = 0xffffffff;
        white = createTexture(1, 1, &pixel);
    }
    return find<Texture>(white);
}
}

bool isTexture(Handle h) { return find<Texture>(h) != nullptr; }
uint64_t uiTexture(Handle h)
{
    if (!uiReady) return 0;
    auto t = sample(h);
    if (!t->ui || t->registration != uiGeneration) {
        if (uiTextureCount >= uiTextureLimit)
            check(VK_ERROR_OUT_OF_POOL_MEMORY, "ImGui texture registration");
        t->ui = ImGui_ImplVulkan_AddTexture(t->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if (!t->ui) throw std::runtime_error("UI sampled image descriptor unavailable");
        ++uiTextureCount;
        t->registration = uiGeneration;
    }
    return reinterpret_cast<uint64_t>(t->ui);
}

Handle createTexture(int w, int h, const void* rgba, bool nearest)
{
    if (!rgba) return 0;
    auto texture = std::make_unique<Texture>(w, h, nearest, false);
    auto staging = std::make_unique<Buffer>();
    size_t bytes = size_t(w) * h * 4;
    if (trace::enabled) { ++trace::counts.uploads; trace::counts.uploadBytes += bytes; }
    failCreation(Test::Fault::UploadBuffer, "vmaCreateBuffer(upload)");
    staging->create(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Buffer::Access::Write);
    staging->write(rgba, bytes);
    upload([&](VkCommandBuffer cmd) {
        auto& dst = texture->color;
        dst.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {uint32_t(w), uint32_t(h), 1};
        vkCmdCopyBufferToImage(cmd, staging->buffer, dst.image, dst.layout, 1, &copy);
        dst.transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    retiring.push_back(std::move(staging));
    return store(std::move(texture));
}

static std::vector<uint32_t> readPixels(Handle handle, bool centerOnly)
{
    requireReadback();
    auto& t = *resources.at(handle);
    auto& image = dynamic_cast<Texture&>(t);
    Buffer result;
    const size_t count = centerOnly ? 1 : size_t(image.extent.width) * image.extent.height;
    const auto bytes = count * sizeof(uint32_t);
    std::vector<uint32_t> pixels(count);
    result.create(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Access::Read);
    upload([&](VkCommandBuffer cmd) {
        image.color.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        if (centerOnly) {
            copy.imageOffset = {int(image.extent.width/2), int(image.extent.height/2), 0};
            copy.imageExtent = {1,1,1};
        } else copy.imageExtent = {image.extent.width, image.extent.height, 1};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copyToHost(cmd, image.color.image, copy, result);
        image.color.transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    finishReadback(result, pixels.data(), bytes);
    return pixels;
}

uint32_t readCenter(Handle h) { return readPixels(h, true).front(); }
std::vector<uint32_t> Test::rgba(Handle h) { return readPixels(h, false); }

std::vector<uint8_t> captureCamera(Handle handle, int& width, int& height)
{
    auto* texture = find<Texture>(handle);
    if (!texture || !texture->depth.view || texture->color.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
        throw std::runtime_error("Camera has no rendered frame.");
    width = int(texture->extent.width);
    height = int(texture->extent.height);
    auto pixels = readPixels(handle, false);
    std::vector<uint8_t> rgba(pixels.size()*4);
    for (int y=0; y<height; ++y)
        memcpy(rgba.data()+size_t(y)*width*4, pixels.data()+size_t(height-1-y)*width, size_t(width)*4);
    for (size_t i=3;i<rgba.size();i+=4) rgba[i]=255;
    return rgba;
}

std::vector<uint8_t> capturePanel(ImDrawData& panel, int width, int height)
{
    const auto format = swap.SurfaceFormat.format;
    bool bgra = format==VK_FORMAT_B8G8R8A8_UNORM || format==VK_FORMAT_B8G8R8A8_SRGB;
    if (!bgra && format!=colorFormat && format!=VK_FORMAT_R8G8B8A8_SRGB)
        throw std::runtime_error("Unsupported panel pixel format.");
    if (width<1 || height<1 || uint64_t(width)*height>100000000 || !panel.TotalVtxCount)
        throw std::runtime_error("No readable panel content.");
    // The ImGui backend rotates its own upload buffers. Finish the main and detached
    // submissions before replaying only the selected lists into a cleared image.
    requireReadback();
    VkExtent2D extent{uint32_t(width),uint32_t(height)};
    VkImageFormatProperties panelLimits{};
    if (!fits(extent, imageLimits->framebuffer) || !imageSupport(gpu, format,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, panelLimits) || !fits(extent, panelLimits))
        throw std::runtime_error("Unsupported panel extent or transfer format");
    struct Pass {
        VkRenderPass handle{};
        ~Pass() { if (handle) vkDestroyRenderPass(device,handle,nullptr); }
    } pass;
    auto attachment=swap.AttachmentDesc;
    attachment.format=format;
    attachment.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
    attachment.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    attachment.finalLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.colorAttachmentCount=1;
    subpass.pColorAttachments=&ref;
    VkSubpassDependency dependency{VK_SUBPASS_EXTERNAL,0,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,0,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    info.attachmentCount=info.subpassCount=info.dependencyCount=1;
    info.pAttachments=&attachment;
    info.pSubpasses=&subpass;
    info.pDependencies=&dependency;
    check(vkCreateRenderPass(device,&info,nullptr,&pass.handle), "vkCreateRenderPass");
    BenchmarkImage target;
    target.color.create(extent,format,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fb.renderPass=pass.handle;
    fb.attachmentCount=fb.layers=1;
    fb.pAttachments=&target.color.view;
    fb.width=extent.width;
    fb.height=extent.height;
    check(vkCreateFramebuffer(device,&fb,nullptr,&target.framebuffer), "vkCreateFramebuffer");
    Buffer result;
    const auto bytes=size_t(width)*height*4;
    std::vector<uint8_t> rgba(bytes);
    result.create(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,Buffer::Access::Read);
    upload([&](VkCommandBuffer cmd) {
        auto bg=ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
        VkClearValue clear{};
        clear.color={{bg.x,bg.y,bg.z,1.f}};
        VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        begin.renderPass=pass.handle;
        begin.framebuffer=target.framebuffer;
        begin.renderArea.extent=extent;
        begin.clearValueCount=1;
        begin.pClearValues=&clear;
        vkCmdBeginRenderPass(cmd,&begin,VK_SUBPASS_CONTENTS_INLINE);
        ImGui_ImplVulkan_RenderDrawData(&panel,cmd);
        vkCmdEndRenderPass(cmd);
        target.color.layout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        target.color.transition(cmd,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        copy.imageExtent={extent.width,extent.height,1};
        copyToHost(cmd,target.color.image,copy,result);
    });
    finishReadback(result, rgba.data(), bytes);
    for (size_t i=0;i<bytes;i+=4) {
        if (bgra) std::swap(rgba[i],rgba[i+2]);
        rgba[i+3]=255;
    }
    return rgba;
}

bool hasImageDetail(Handle h)
{
    if (!isTexture(h)) return false;
    auto pixels = readPixels(h, false);
    return std::any_of(pixels.begin(), pixels.end(), [&](uint32_t p) { return p != pixels.front(); });
}

namespace {

struct Pipeline : Resource {
    VkShaderModule stages[2]{};
    VkDescriptorSetLayout bindings{};
    VkPipelineLayout layout{};
    VkPipeline variants[32]{};
    uint32_t attributes{}, samplers{}, bytes{};
    ~Pipeline()
    {
        for (auto p : variants) if (p) vkDestroyPipeline(device, p, nullptr);
        for (auto m : stages) if (m) vkDestroyShaderModule(device, m, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (bindings) vkDestroyDescriptorSetLayout(device, bindings, nullptr);
    }
    void init(const Program& program)
    {
        attributes = program.attributes;
        bytes = program.blockSize;
        std::vector<VkDescriptorSetLayoutBinding> entries;
        if (bytes) entries.push_back({0,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,1,VK_SHADER_STAGE_ALL_GRAPHICS,nullptr});
        for (auto& field : program.uniforms) {
            if (field.type == Double && !supportsDouble) throw std::runtime_error("Shader needs float64");
            if (field.type == Sampler2D)
                entries.push_back({++samplers, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_ALL_GRAPHICS,nullptr});
        }
        if (samplers > 16 || bytes > properties.limits.maxUniformBufferRange)
            throw std::runtime_error("Material exceeds descriptor or uniform limits");
        VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        set.bindingCount = uint32_t(entries.size());
        set.pBindings = entries.data();
        check(vkCreateDescriptorSetLayout(device, &set, nullptr, &bindings), "vkCreateDescriptorSetLayout");
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount = 1;
        pl.pSetLayouts = &bindings;
        check(vkCreatePipelineLayout(device, &pl, nullptr, &layout), "vkCreatePipelineLayout");
        for (int i = 0; i < 2; ++i) {
            const auto& code = i ? program.fragment : program.vertex;
            VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            module.codeSize = code.size() * sizeof(uint32_t);
            module.pCode = code.data();
            if (i == 1) failCreation(Test::Fault::FragmentModule, "vkCreateShaderModule(fragment)");
            check(vkCreateShaderModule(device, &module, nullptr, &stages[i]), "vkCreateShaderModule");
        }
    }

    VkPipeline get(DrawOptions state)
    {
        auto& pipeline = variants[(state.lines ? 1 : 0) | (state.wireframe ? 2 : 0) |
            (state.depth ? 4 : 0) | (state.cull ? 8 : 0) | (state.blend ? 16 : 0)];
        if (pipeline) return pipeline;
        trace::Timer timer{trace::counts.pipelineNs};
        if (trace::enabled) ++trace::counts.variants;
        VkPipelineShaderStageCreateInfo shaders[2]{};
        for (int i = 0; i < 2; ++i) {
            shaders[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            shaders[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
            shaders[i].module = stages[i];
            shaders[i].pName = "main";
        }
        VkVertexInputBindingDescription binding{0, sizeof(VertexData), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription inputs[3]{};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &binding;
        vi.pVertexAttributeDescriptions = inputs;
        for (uint32_t i = 0; i < 3; ++i)
            if (attributes & (1u << i))
                inputs[vi.vertexAttributeDescriptionCount++] = {i,0,i == 2 ? VK_FORMAT_R32G32_SFLOAT : VK_FORMAT_R32G32B32_SFLOAT,i*12};
        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = state.lines ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkDynamicState dynamicStates[]{VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = dynamicStates;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode = state.wireframe && supportsLines ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
        raster.lineWidth = 1;
        // Positive viewport height, followed by a vertical flip in the editor image.
        raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
        raster.cullMode = state.cull ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
        VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        depth.depthTestEnable = state.depth;
        depth.depthWriteEnable = state.depth && !state.blend;
        depth.depthCompareOp = VK_COMPARE_OP_LESS;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState color{};
        color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
        if (state.blend) {
            color.blendEnable = true;
            color.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            color.dstColorBlendFactor = color.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            color.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        }
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount = 1;
        blend.pAttachments = &color;
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &colorFormat;
        rendering.depthAttachmentFormat = depthFormat;
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,&rendering};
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
        failCreation(Test::Fault::Pipeline, "vkCreateGraphicsPipelines");
        check(vkCreateGraphicsPipelines(device, nullptr, 1, &ci, nullptr, &pipeline), "vkCreateGraphicsPipelines");
        return pipeline;
    }
};

// Each slot has independent descriptor pools and uniform memory.
struct Batch {
    using Images = std::array<std::pair<VkImageView,VkSampler>,16>;
    std::map<std::pair<VkDescriptorSetLayout,Images>,VkDescriptorSet> sets;
    VkDescriptorPool pool{};
    Buffer data;
    uint32_t draws = 0, used = 0;
    static constexpr unsigned capacity = 1024*1024;
    static constexpr uint32_t maxSets = 256;
    Batch()
    {
        data.create(capacity, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Buffer::Access::Write);
        VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,maxSets},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,4096}};
        VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        ci.maxSets = maxSets;
        ci.poolSizeCount = 2;
        ci.pPoolSizes = sizes;
        check(vkCreateDescriptorPool(device, &ci, nullptr, &pool), "vkCreateDescriptorPool");
    }
    ~Batch() { vkDestroyDescriptorPool(device, pool, nullptr); }
};
std::array<std::vector<std::unique_ptr<Batch>>, framesInFlight> frameBatches;
void resetDraws()
{
    for (auto& b : frameBatches[slot]) {
        if (!b->draws) break;
        check(vkResetDescriptorPool(device, b->pool, 0), "vkResetDescriptorPool");
        b->sets.clear();
        b->used = b->draws = 0;
    }
}

// All host writes precede the submission. A single flush per used buffer is
// sufficient even when the allocator selects non-coherent memory.
void flushDraws()
{
    for (auto& b : frameBatches[slot]) {
        if (!b->draws) break;
        if (b->used) check(vmaFlushAllocation(allocator, b->data.memory, 0, b->used), "vmaFlushAllocation");
    }
}

VkDescriptorSet materialSet(uint32_t& offset, const Pipeline& p, const std::vector<uint8_t>& data, const std::vector<Handle>& textures)
{
    trace::Timer timer{trace::counts.descriptorsNs};
    if (trace::enabled) trace::counts.uniformBytes += data.size();
    if (data.size() != p.bytes || data.size() > Batch::capacity) throw std::runtime_error("Material layout mismatch");
    auto& batches = frameBatches[slot];
    Batch* batch = nullptr;
    for (auto& b : batches) {
        if (trace::enabled) ++trace::counts.probes;
        if (b->sets.size() < Batch::maxSets && b->used + data.size() <= Batch::capacity) { batch = b.get(); break; }
    }
    if (!batch) batch = batches.emplace_back(std::make_unique<Batch>()).get();
    ++batch->draws;
    offset=batch->used;
    if (p.bytes) {
        memcpy(static_cast<uint8_t*>(batch->data.mapped) + offset, data.data(), data.size());
        auto align = uint32_t(properties.limits.minUniformBufferOffsetAlignment);
        batch->used += (p.bytes + align - 1) & ~(align - 1);
    }
    // A dynamic offset selects this draw's constants. Textures and layout
    // identify the immutable set for this frame slot and uniform buffer.
    Batch::Images views{};
    for (uint32_t i=0;i<p.samplers;++i) {
        auto texture=sample(i<textures.size()?textures[i]:0);
        views[i]={texture->color.view,texture->sampler};
    }
    auto key=std::make_pair(p.bindings,views);
    if (auto it=batch->sets.find(key);it!=batch->sets.end()) {
        if (trace::enabled) ++trace::counts.hits;
        return it->second;
    }
    if (trace::enabled) ++trace::counts.sets;
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    alloc.descriptorPool = batch->pool;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &p.bindings;
    VkDescriptorSet set;
    check(vkAllocateDescriptorSets(device, &alloc, &set), "vkAllocateDescriptorSets");
    VkDescriptorBufferInfo buffer{batch->data.buffer, 0, p.bytes};
    VkDescriptorImageInfo images[16]{};
    VkWriteDescriptorSet writes[17]{};
    uint32_t count = 0;
    if (p.bytes) {
        writes[count++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,0,0,1,
            VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,nullptr,&buffer,nullptr};
    }
    for (uint32_t i = 0; i < p.samplers; ++i) {
        images[i] = {views[i].second,views[i].first,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        writes[count++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,i+1,0,1,
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,&images[i],nullptr,nullptr};
    }
    vkUpdateDescriptorSets(device, count, writes, 0, nullptr);
    batch->sets.emplace(key,set);
    return set;
}
}

Handle createProgram(const Program& program)
{
    validateProgram(program,supportsDouble);
    auto pipeline = std::make_unique<Pipeline>();
    pipeline->init(program);
    pipeline->get({false,false,true,false});
    return store(std::move(pipeline));
}

namespace {
Texture* activeTarget;
Handle activeHandle;
}

Handle createTarget(int width, int height)
{
    auto image = std::make_unique<Texture>(width, height, false, true);
    // The initial clear also covers every subsequent frame of an empty camera.
    image->blank = true;
    upload([&](VkCommandBuffer cmd) {
        image->color.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkClearColorValue clear{{0.5f,0.5f,0.5f,1}};
        VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        vkCmdClearColorImage(cmd,image->color.image,image->color.layout,&clear,1,&range);
        image->color.transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    return store(std::move(image));
}

void beginTarget(Handle h, bool empty)
{
    requireOwner();
    if (!recording()) return;
    auto target = find<Texture>(h);
    if (!target || !target->depth.view || activeTarget) throw std::runtime_error("Invalid render target");
    if (empty && target->blank) return;
    target->blank = true;
    activeTarget = target;
    if (trace::enabled) {
        activeHandle = h;
        ++trace::counts.targets;
        fprintf(stderr, "RENDER1 target session=%llu attempt=%llu slot=%u handle=%u extent=%ux%u\n",
            trace::session, trace::attempt, slot, h, target->extent.width, target->extent.height);
    }
    target->color.transition(commands, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    target->depth.transition(commands, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = target->color.view;
    color.imageLayout = target->color.layout;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = {{0.5f,0.5f,0.5f,1.0f}};
    auto depth = color;
    depth.imageView = target->depth.view;
    depth.imageLayout = target->depth.layout;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.clearValue.depthStencil = {1,0};
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea.extent = target->extent;
    info.layerCount = info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    info.pDepthAttachment = &depth;
    vkCmdBeginRendering(commands, &info);
    VkViewport viewport{0,0,float(target->extent.width),float(target->extent.height),0,1};
    vkCmdSetViewport(commands,0,1,&viewport);
    vkCmdSetScissor(commands,0,1,&info.renderArea);
}

void endTarget()
{
    requireOwner();
    if (!recording() || !activeTarget) return;
    vkCmdEndRendering(commands);
    activeTarget->color.transition(commands,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    flights[slot].graphicsTimes.mark(commands, "camera", activeHandle);
    activeTarget = nullptr;
}

void draw(Handle mesh, Handle shader, DrawOptions state, const std::vector<uint8_t>& data, const std::vector<Handle>& textures)
{
    requireOwner();
    if (!recording()) return;
    auto m = find<Mesh>(mesh);
    if (m && m->data.mapped && m->streamSlot != current.slot)
        throw std::logic_error("Cannot borrow another flight's streaming mesh");
    auto p = find<Pipeline>(shader);
    if (!activeTarget || !m || !p) return;
    activeTarget->blank = false;
    uint32_t dynamicOffset;
    auto set = materialSet(dynamicOffset,*p,data,textures);
    auto pipeline = p->get(state);
    if (trace::enabled) {
        auto& c = trace::counts;
        ++c.draws;
        if (!state.lines) c.triangles += (m->indices ? m->indices : m->vertices) / 3;
        if (boundMesh != m->data.buffer) ++c.meshBinds;
        if (boundPipeline != pipeline) ++c.pipelineBinds;
    }
    if (boundPipeline != pipeline) {
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        boundPipeline = pipeline;
    }
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, p->layout, 0, 1, &set, p->bytes?1:0, &dynamicOffset);
    if (boundMesh!=m->data.buffer) {
        boundMesh=m->data.buffer;
        VkDeviceSize offset=0;
        vkCmdBindVertexBuffers(commands,0,1,&boundMesh,&offset);
        if (m->indices) vkCmdBindIndexBuffer(commands,boundMesh,m->indexOffset,VK_INDEX_TYPE_UINT32);
    }
    if (m->indices) {
        vkCmdDrawIndexed(commands, m->indices, 1, 0, 0, 0);
    } else vkCmdDraw(commands, m->vertices, 1, 0, 0);
}

static void createUiPool()
{
    uiTextureLimit = consume(Test::Fault::SmallUiPool) ? IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE : 4096;
    uiTextureCount = 0;
    // Leave room for backend-managed font textures even at the engine registration limit.
    VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, uiTextureLimit + IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE},
        {VK_DESCRIPTOR_TYPE_SAMPLER, IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE}
    };
    VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    ci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    ci.maxSets = sizes[0].descriptorCount + sizes[1].descriptorCount;
    ci.poolSizeCount = 2;
    ci.pPoolSizes = sizes;
    VkDescriptorPool pool{};
    failCreation(Test::Fault::UiPool, "vkCreateDescriptorPool(UI)");
    check(vkCreateDescriptorPool(device, &ci, nullptr, &pool), "vkCreateDescriptorPool(UI)");
    uiPool = pool;
}

static void releaseUI()
{
    if (ImGui::GetIO().BackendRendererUserData) ImGui_ImplVulkan_Shutdown();
    vkDestroyDescriptorPool(device, uiPool, nullptr);
    uiPool = nullptr;
    ImGui_ImplSDL3_Shutdown();
}

void initUI()
{
    if (!swap.Swapchain && !rebuild()) throw std::runtime_error("No drawable window");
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
    info.CheckVkResultFn = [](VkResult r) { if (r < 0) check(r, "ImGui Vulkan backend"); };
    try {
        createUiPool();
        info.DescriptorPool = uiPool;
        if (!ImGui_ImplVulkan_Init(&info)) throw std::runtime_error("Vulkan UI initialization failed");
        Presentation::installViewportCallbacks();
        failCreation(Test::Fault::UiBackend, "Vulkan UI backend");
    } catch (...) {
        releaseUI();
        throw;
    }
    ++uiGeneration;
    uiReady = true;
}

void shutdownUI()
{
    if (!uiReady) return;
    vkDeviceWaitIdle(device);
    uiReady = false;
    releaseUI();
}

void shutdown()
{
    shutdownUI();
    if (device && vkDeviceWaitIdle(device) == VK_SUCCESS) {
        for (auto& f : flights) {
            if (f.pending) {
                f.graphicsTimes.collect();
                f.uploadTimes.collect();
            }
        }
    }
    memorySnapshot("idle");
    transferTimes.release();
    for (auto& f : flights) {
        f.graphicsTimes.release();
        f.uploadTimes.release();
    }
    releaseBenchmarkImages();
    Presentation::destroy(swap);
    for (auto& f : flights) Presentation::releaseSlot(f.frame,f.acquire);
    for (auto& f : flights) f = {};
    uploads = commands = nullptr;
    slot = nextSlot = 0;
    activeTarget = nullptr;
    boundPipeline = nullptr;
    boundMesh = nullptr;
    renderOnly = false;
    current = {};
    fault = Test::Fault::None;
    swap.AttachmentDesc.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    dirty = true;
    resources.clear();
    retiring.clear();
    if (uploadPool) vkDestroyCommandPool(device, uploadPool, nullptr);
    uploadPool = nullptr;
    for (auto& list : frameBatches) list.clear();
    if (nearestSampler) vkDestroySampler(device, nearestSampler, nullptr);
    if (linearSampler) vkDestroySampler(device, linearSampler, nullptr);
    nearestSampler = linearSampler = nullptr;
    white = 0;
    memorySnapshot("released");
    if (allocator) vmaDestroyAllocator(allocator);
    if (device) vkDestroyDevice(device, nullptr);
    if (swap.Surface) SDL_Vulkan_DestroySurface(instance, swap.Surface, nullptr);
    if (messenger) {
        auto release = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance,"vkDestroyDebugUtilsMessengerEXT"));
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
    vsync=true;
}
}

bool Presentation::resizeSecondary(Window& w, int width, int height)
{
    using namespace Graphics;
    if (width<=0 || height<=0) return false;
    VkBool32 supported{};
    check(vkGetPhysicalDeviceSurfaceSupportKHR(gpu,family,w.Surface,&supported),"vkGetPhysicalDeviceSurfaceSupportKHR(secondary)");
    if (!supported) throw std::runtime_error("Detached surface cannot present on the graphics queue");
    SurfaceChoice choice;
    if (auto reason=inspectSurface(gpu,*imageLimits,{uint32_t(width),uint32_t(height)},false,choice,w.Surface))
        throw std::runtime_error(reason);
    if (!choice.extent.width || !choice.extent.height) return false;
    if (choice.format.format!=swap.SurfaceFormat.format)
        throw std::runtime_error("Detached surface format is incompatible with the UI pipeline");
    buildSurface(w,choice,true);
    return true;
}

