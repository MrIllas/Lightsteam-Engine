#include "Graphics.h"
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
void check(VkResult result)
{
    if (result != VK_SUCCESS)
        throw std::runtime_error("Vulkan operation failed: " + std::to_string(result));
}

std::atomic<int> errors{};
uint64_t presented;
VKAPI_ATTR VkBool32 VKAPI_CALL report(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void*)
{
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ++errors;
    fprintf(stderr, "%s\n", data->pMessage);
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
ImGui_ImplVulkanH_Window swap;
bool supportsDouble, supportsLines, playerOutput;
void blitGame(Handle target);

void chooseDevice()
{
    uint32_t count = 0;
    check(vkEnumeratePhysicalDevices(instance, &count, nullptr));
    std::vector<VkPhysicalDevice> devices(count);
    check(vkEnumeratePhysicalDevices(instance, &count, devices.data()));
    int best = -1;
    for (auto candidate : devices) {
        VkPhysicalDeviceProperties info;
        vkGetPhysicalDeviceProperties(candidate, &info);
        if (info.apiVersion < VK_API_VERSION_1_3) continue;
        VkPhysicalDeviceVulkan13Features features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 caps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features};
        vkGetPhysicalDeviceFeatures2(candidate, &caps);
        if (!features.dynamicRendering) continue;
        uint32_t n = 0;
        check(vkEnumerateDeviceExtensionProperties(candidate, nullptr, &n, nullptr));
        std::vector<VkExtensionProperties> extensions(n);
        check(vkEnumerateDeviceExtensionProperties(candidate, nullptr, &n, extensions.data()));
        if (std::none_of(extensions.begin(), extensions.end(), [](const auto& e) {
            return !strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        })) continue;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &n, nullptr);
        std::vector<VkQueueFamilyProperties> families(n);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &n, families.data());
        for (uint32_t i = 0; i < n; ++i) {
            VkBool32 present = false;
            check(vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, swap.Surface, &present));
            if (!present || !(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            int score = info.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 1;
            if (score <= best) continue;
            best = score;
            gpu = candidate;
            properties = info;
            family = i;
            supportsDouble = caps.features.shaderFloat64;
            supportsLines = caps.features.fillModeNonSolid;
        }
    }
    if (best < 0) throw std::runtime_error("No Vulkan 1.3 graphics device with dynamic rendering and presentation");
}
}

int validationErrors() { return errors.load(); }
std::string deviceName() { return properties.deviceName; }
std::string apiVersion()
{
    auto v = properties.apiVersion;
    return std::to_string(VK_API_VERSION_MAJOR(v)) + "." + std::to_string(VK_API_VERSION_MINOR(v))
        + "." + std::to_string(VK_API_VERSION_PATCH(v));
}

void initialize(SDL_Window* native, bool validation, bool player)
{
    playerOutput = player;
    presented = 0;
    window = native;
    errors = 0;
    uint32_t count = 0;
    auto names = SDL_Vulkan_GetInstanceExtensions(&count);
    if (!names) throw std::runtime_error(SDL_GetError());
    std::vector<const char*> extensions(names, names + count);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Lightsteam Engine";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    const char* layer = "VK_LAYER_KHRONOS_validation";
    if (validation) {
        ci.enabledLayerCount = 1;
        ci.ppEnabledLayerNames = &layer;
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
    ci.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    ci.ppEnabledExtensionNames = extensions.data();
    auto result = vkCreateInstance(&ci, nullptr, &instance);
    if (result == VK_ERROR_LAYER_NOT_PRESENT && validation)
        throw std::runtime_error("Install the Vulkan SDK validation layers or set VK_LAYER_PATH to the SDK Bin directory");
    check(result);
    if (validation) {
        VkDebugUtilsMessengerCreateInfoEXT debug{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        debug.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        debug.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        debug.pfnUserCallback = report;
        auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance,"vkCreateDebugUtilsMessengerEXT"));
        if (!create) throw std::runtime_error("Missing debug utils extension");
        check(create(instance, &debug, nullptr, &messenger));
    }
    if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &swap.Surface))
        throw std::runtime_error(SDL_GetError());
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
    const char* extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    dc.enabledExtensionCount = 1;
    dc.ppEnabledExtensionNames = &extension;
    dc.queueCreateInfoCount = 1;
    dc.pQueueCreateInfos = &q;
    dc.pEnabledFeatures = &enabled;
    check(vkCreateDevice(gpu, &dc, nullptr, &device));
    vkGetDeviceQueue(device, family, 0, &queue);
    VmaAllocatorCreateInfo ac{};
    ac.vulkanApiVersion = app.apiVersion;
    ac.instance = instance;
    ac.physicalDevice = gpu;
    ac.device = device;
    check(vmaCreateAllocator(&ac, &allocator));
}

namespace {
bool dirty = true, vsync = true;
bool renderOnly;
VkFramebuffer benchmarkFramebuffer(uint32_t index);
void releaseBenchmarkImages();

struct Resource {
    virtual ~Resource() = default;
};
struct Flight {
    VkFence pending{};
    VkCommandBuffer transfers{};
    std::vector<std::unique_ptr<Resource>> retired;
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

// A frame fence covers draw data, staging buffers and resources last used in
// this submission, including any secondary viewports submitted on the queue.
void waitFor(Flight& flight)
{
    if (!flight.pending) return;
    check(vkWaitForFences(device, 1, &flight.pending, VK_TRUE, UINT64_MAX));
    flight.pending = nullptr;
    if (flight.transfers) {
        vkFreeCommandBuffers(device, uploadPool, 1, &flight.transfers);
        flight.transfers = nullptr;
    }
    flight.retired.clear();
}

bool rebuild()
{
    int w, h;
    if (!SDL_GetWindowSizeInPixels(window, &w, &h) || w <= 0 || h <= 0 ||
        (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) return false;
    // The swapchain helper replaces the command pools and fences as well.
    finishFrames();
    const VkFormat formats[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM};
    swap.SurfaceFormat = ImGui_ImplVulkanH_SelectSurfaceFormat(gpu, swap.Surface, formats, 2, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR);
    VkPresentModeKHR modes[] = {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_FIFO_KHR};
    if (playerOutput) std::swap(modes[0], modes[1]);
    swap.PresentMode = vsync ? VK_PRESENT_MODE_FIFO_KHR : ImGui_ImplVulkanH_SelectPresentMode(gpu, swap.Surface, modes, 3);
    if (renderOnly) {
        releaseBenchmarkImages();
        swap.AttachmentDesc.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    VkSurfaceCapabilitiesKHR caps{};
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, swap.Surface, &caps));
    // Keep a spare image for mailbox fallback so the player can render while a frame awaits refresh.
    // The Windows editor had more frame-time spikes with a third mailbox image.
    const bool spare = swap.PresentMode == VK_PRESENT_MODE_FIFO_KHR ||
                       (playerOutput && swap.PresentMode == VK_PRESENT_MODE_MAILBOX_KHR);
    const auto desired = spare ? framesInFlight + 1 : framesInFlight;
    uint32_t count = std::max(caps.minImageCount, desired);
    if (caps.maxImageCount) count = std::min(count, caps.maxImageCount);
    if (count < framesInFlight) throw std::runtime_error("At least two swapchain images are required");
    if (playerOutput && !(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
        throw std::runtime_error("Window surface does not support game presentation.");
    ImGui_ImplVulkanH_CreateOrResizeWindow(instance, gpu, device, &swap, family, nullptr, w, h, count,
        playerOutput ? VK_IMAGE_USAGE_TRANSFER_DST_BIT : 0);
    if (!swap.Swapchain || swap.ImageCount < framesInFlight) throw std::runtime_error("Swapchain unavailable");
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

void beginFrame()
{
    if (dirty && !rebuild()) return;
    // Command pools and acquire semaphores rotate by CPU slot. Only the
    // framebuffer and the presentation semaphore follow the acquired image.
    slot = nextSlot;
    waitFor(flights[slot]);
    if (renderOnly) {
        swap.FrameIndex = slot;
    } else {
        auto acquire = swap.FrameSemaphores[slot].ImageAcquiredSemaphore;
        auto result = vkAcquireNextImageKHR(device, swap.Swapchain, UINT64_MAX, acquire, nullptr, &swap.FrameIndex);
        if (result == VK_ERROR_OUT_OF_DATE_KHR) { resize(); return; }
        if (result == VK_SUBOPTIMAL_KHR) resize(); else check(result);
    }
    boundPipeline = nullptr;
    boundMesh = nullptr;
    resetDraws();
    auto& frame = swap.Frames[slot];
    check(vkResetCommandPool(device, frame.CommandPool, 0));
    commands = frame.CommandBuffer;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(commands, &begin));
}

void present(ImDrawData* data, Handle gameTarget)
{
    const bool platforms = data && (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable);
    if (!commands) {
        if (platforms) ImGui::UpdatePlatformWindows();
        return;
    }

    auto& flight = flights[slot];
    auto& frame = swap.Frames[slot];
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
    check(vkEndCommandBuffer(commands));
    flushDraws();

    if (platforms) ImGui::UpdatePlatformWindows();
    const bool detached = platforms && ImGui::GetPlatformIO().Viewports.Size > 1;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    VkPipelineStageFlags stage = blit ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (!renderOnly) {
        submit.pWaitDstStageMask = &stage;
        submit.waitSemaphoreCount = submit.signalSemaphoreCount = 1;
        submit.pWaitSemaphores = &swap.FrameSemaphores[slot].ImageAcquiredSemaphore;
        submit.pSignalSemaphores = &swap.FrameSemaphores[swap.FrameIndex].RenderCompleteSemaphore;
    }
    // Upload barriers in the first command buffer make new assets visible to
    // this frame. Keep the staging allocations alive until the same fence.
    VkCommandBuffer buffers[]{uploads, commands};
    if (uploads) check(vkEndCommandBuffer(uploads));
    submit.commandBufferCount = uploads ? 2 : 1;
    submit.pCommandBuffers = uploads ? buffers : &buffers[1];
    check(vkResetFences(device, 1, &frame.Fence));
    check(vkQueueSubmit(queue, 1, &submit, detached ? VK_NULL_HANDLE : frame.Fence));
    flight.transfers = uploads;
    uploads = commands = nullptr;

    if (renderOnly) {
        ++presented;
    } else {
        VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        info.waitSemaphoreCount = info.swapchainCount = 1;
        info.pWaitSemaphores = submit.pSignalSemaphores;
        info.pSwapchains = &swap.Swapchain;
        info.pImageIndices = &swap.FrameIndex;
        auto result = vkQueuePresentKHR(queue, &info);
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) resize();
        else check(result);
        if (result != VK_ERROR_OUT_OF_DATE_KHR) ++presented;
    }
    if (detached) {
        ImGui::RenderPlatformWindowsDefault();
        // Fence the tail of the same queue, including the detached windows.
        check(vkQueueSubmit(queue, 0, nullptr, frame.Fence));
    }
    flight.pending = frame.Fence;
    flight.retired.swap(retiring);
    nextSlot = (slot + 1) % framesInFlight;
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
    VkBuffer buffer{};
    VmaAllocation memory{};
    void* mapped{};
    Buffer() = default;
    Buffer(const Buffer&) = delete;
    ~Buffer() { if (buffer) vmaDestroyBuffer(allocator, buffer, memory); }

    void create(VkDeviceSize bytes, VkBufferUsageFlags usage, bool host)
    {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = bytes;
        info.usage = usage;
        VmaAllocationCreateInfo alloc{};
        alloc.usage = host ? VMA_MEMORY_USAGE_AUTO : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        if (host) alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo result{};
        check(vmaCreateBuffer(allocator, &info, &alloc, &buffer, &memory, &result));
        mapped = result.pMappedData;
    }
    void write(const void* src, size_t bytes, size_t offset = 0)
    {
        memcpy(static_cast<char*>(mapped) + offset, src, bytes);
        check(vmaFlushAllocation(allocator, memory, offset, bytes));
    }
};

// Lazily build a single transfer list for all assets uploaded before present.
template<class Record> void upload(Record&& record)
{
    if (!uploadPool) {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.queueFamilyIndex = family;
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        check(vkCreateCommandPool(device, &pool, nullptr, &uploadPool));
    }
    if (!uploads) {
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = uploadPool;
        alloc.commandBufferCount = 1;
        check(vkAllocateCommandBuffers(device, &alloc, &uploads));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(uploads, &begin));
    }
    record(uploads);
}

// Diagnostics and on-demand screenshots wait for their own transfer.
void flushReadback()
{
    check(vkEndCommandBuffer(uploads));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &uploads;
    VkFenceCreateInfo ci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence done;
    check(vkCreateFence(device, &ci, nullptr, &done));
    auto result = vkQueueSubmit(queue, 1, &submit, done);
    if (result == VK_SUCCESS) result = vkWaitForFences(device, 1, &done, VK_TRUE, UINT64_MAX);
    vkDestroyFence(device, done, nullptr);
    check(result);
    vkFreeCommandBuffers(device, uploadPool, 1, &uploads);
    uploads = nullptr;
}

struct Mesh : Resource {
    Buffer data;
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
    auto staging = std::make_unique<Buffer>();
    staging->create(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
    staging->write(vertices, mesh->indexOffset);
    if (indexCount) staging->write(indices, bytes - mesh->indexOffset, mesh->indexOffset);
    mesh->data.create(bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
        VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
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
    size_t bytes = vertices.size() * sizeof(VertexData);
    auto mesh = find<Mesh>(slotMesh);
    if (!mesh || !mesh->data.mapped || mesh->indexOffset < bytes) {
        destroy(slotMesh);
        auto fresh = std::make_unique<Mesh>();
        fresh->indexOffset = std::max<size_t>(4096, bytes + bytes / 2);
        fresh->data.create(fresh->indexOffset, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true);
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
constexpr VkFormat colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat depthFormat = VK_FORMAT_D32_SFLOAT;
bool uiReady;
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
        check(vmaCreateImage(allocator, &ci, &ac, &image, &allocation, nullptr));
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = image;
        vi.format = format;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.subresourceRange = {aspect, 0, 1, 0, 1};
        check(vkCreateImageView(device, &vi, nullptr, &view));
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
        check(vkCreateFramebuffer(device, &info, nullptr, &target->framebuffer));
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
    bool blank = false;
    ~Texture() {
        if (ui && uiReady) ImGui_ImplVulkan_RemoveTexture(ui);
        if (sampler) vkDestroySampler(device, sampler, nullptr);
    }
    Texture(int w, int h, bool nearest, bool target)
    {
        if (w < 1 || h < 1 || uint32_t(w) > properties.limits.maxImageDimension2D ||
            uint32_t(h) > properties.limits.maxImageDimension2D) throw std::runtime_error("Invalid texture extent");
        extent = {uint32_t(w), uint32_t(h)};
        color.create(extent, colorFormat, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT | (target ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0));
        if (target) depth.create(extent, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
        VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        ci.magFilter = ci.minFilter = nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        check(vkCreateSampler(device, &ci, nullptr, &sampler));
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
    if (!t->ui) t->ui = ImGui_ImplVulkan_AddTexture(t->color.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return reinterpret_cast<uint64_t>(t->ui);
}

Handle createTexture(int w, int h, const void* rgba, bool nearest)
{
    if (!rgba) return 0;
    auto texture = std::make_unique<Texture>(w, h, nearest, false);
    auto staging = std::make_unique<Buffer>();
    size_t bytes = size_t(w) * h * 4;
    staging->create(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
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
    finishFrames();
    auto& t = *resources.at(handle);
    auto& image = dynamic_cast<Texture&>(t);
    Buffer result;
    const size_t count = centerOnly ? 1 : size_t(image.extent.width) * image.extent.height;
    const auto bytes = count * sizeof(uint32_t);
    result.create(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
    upload([&](VkCommandBuffer cmd) {
        image.color.transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        if (centerOnly) {
            copy.imageOffset = {int(image.extent.width/2), int(image.extent.height/2), 0};
            copy.imageExtent = {1,1,1};
        } else copy.imageExtent = {image.extent.width, image.extent.height, 1};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        vkCmdCopyImageToBuffer(cmd, image.color.image, image.color.layout, result.buffer, 1, &copy);
        image.color.transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    flushReadback();
    check(vmaInvalidateAllocation(allocator, result.memory, 0, bytes));
    std::vector<uint32_t> pixels(count);
    memcpy(pixels.data(), result.mapped, bytes);
    return pixels;
}

uint32_t readCenter(Handle h) { return readPixels(h, true).front(); }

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
    finishFrames();
    VkExtent2D extent{uint32_t(width),uint32_t(height)};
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
    check(vkCreateRenderPass(device,&info,nullptr,&pass.handle));
    BenchmarkImage target;
    target.color.create(extent,format,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fb.renderPass=pass.handle;
    fb.attachmentCount=fb.layers=1;
    fb.pAttachments=&target.color.view;
    fb.width=extent.width;
    fb.height=extent.height;
    check(vkCreateFramebuffer(device,&fb,nullptr,&target.framebuffer));
    Buffer result;
    const auto bytes=size_t(width)*height*4;
    result.create(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,true);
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
        vkCmdCopyImageToBuffer(cmd,target.color.image,target.color.layout,result.buffer,1,&copy);
    });
    flushReadback();
    check(vmaInvalidateAllocation(allocator,result.memory,0,bytes));
    std::vector<uint8_t> rgba(bytes);
    memcpy(rgba.data(),result.mapped,bytes);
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
        check(vkCreateDescriptorSetLayout(device, &set, nullptr, &bindings));
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount = 1;
        pl.pSetLayouts = &bindings;
        check(vkCreatePipelineLayout(device, &pl, nullptr, &layout));
        for (int i = 0; i < 2; ++i) {
            const auto& code = i ? program.fragment : program.vertex;
            VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            module.codeSize = code.size() * sizeof(uint32_t);
            module.pCode = code.data();
            check(vkCreateShaderModule(device, &module, nullptr, &stages[i]));
        }
    }

    VkPipeline get(DrawOptions state)
    {
        auto& pipeline = variants[(state.lines ? 1 : 0) | (state.wireframe ? 2 : 0) |
            (state.depth ? 4 : 0) | (state.cull ? 8 : 0) | (state.blend ? 16 : 0)];
        if (pipeline) return pipeline;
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
        color.colorWriteMask = 15;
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
        check(vkCreateGraphicsPipelines(device, nullptr, 1, &ci, nullptr, &pipeline));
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
    Batch()
    {
        data.create(capacity, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true);
        VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,256},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,4096}};
        VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        ci.maxSets = 256;
        ci.poolSizeCount = 2;
        ci.pPoolSizes = sizes;
        check(vkCreateDescriptorPool(device, &ci, nullptr, &pool));
    }
    ~Batch() { vkDestroyDescriptorPool(device, pool, nullptr); }
};
std::array<std::vector<std::unique_ptr<Batch>>, framesInFlight> frameBatches;
void resetDraws()
{
    for (auto& b : frameBatches[slot]) {
        if (!b->draws) break;
        check(vkResetDescriptorPool(device, b->pool, 0));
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
        if (b->used) check(vmaFlushAllocation(allocator, b->data.memory, 0, b->used));
    }
}

VkDescriptorSet materialSet(uint32_t& offset, const Pipeline& p, const std::vector<uint8_t>& data, const std::vector<Handle>& textures)
{
    if (data.size() != p.bytes || data.size() > Batch::capacity) throw std::runtime_error("Material layout mismatch");
    auto& batches = frameBatches[slot];
    Batch* batch = nullptr;
    for (auto& b : batches)
        if (b->draws < 256 && b->used + data.size() <= Batch::capacity) { batch = b.get(); break; }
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
    if (auto it=batch->sets.find(key);it!=batch->sets.end()) return it->second;
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    alloc.descriptorPool = batch->pool;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &p.bindings;
    VkDescriptorSet set;
    check(vkAllocateDescriptorSets(device, &alloc, &set));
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
    auto pipeline = std::make_unique<Pipeline>();
    pipeline->init(program);
    pipeline->get({false,false,true,false});
    return store(std::move(pipeline));
}

namespace {
Texture* activeTarget;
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
    if (!commands) return;
    auto target = find<Texture>(h);
    if (!target || !target->depth.view || activeTarget) throw std::runtime_error("Invalid render target");
    if (empty && target->blank) return;
    target->blank = true;
    activeTarget = target;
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
    if (!activeTarget) return;
    vkCmdEndRendering(commands);
    activeTarget->color.transition(commands,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    activeTarget = nullptr;
}

void draw(Handle mesh, Handle shader, DrawOptions state, const std::vector<uint8_t>& data, const std::vector<Handle>& textures)
{
    auto m = find<Mesh>(mesh);
    auto p = find<Pipeline>(shader);
    if (!activeTarget || !m || !p) return;
    activeTarget->blank = false;
    uint32_t dynamicOffset;
    auto set = materialSet(dynamicOffset,*p,data,textures);
    auto pipeline = p->get(state);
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
    info.DescriptorPoolSize = 4096;
    info.MinImageCount = 2;
    info.ImageCount = swap.ImageCount;
    info.PipelineInfoMain.RenderPass = swap.RenderPass;
    info.CheckVkResultFn = [](VkResult r) { if (r < 0) check(r); };
    if (!ImGui_ImplVulkan_Init(&info)) throw std::runtime_error("Vulkan UI initialization failed");
    uiReady = true;
}

void shutdownUI()
{
    if (!uiReady) return;
    vkDeviceWaitIdle(device);
    // The backend owns its pool. Do not remove sets after that pool is destroyed.
    uiReady = false;
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
}

void shutdown()
{
    shutdownUI();
    if (device) vkDeviceWaitIdle(device);
    releaseBenchmarkImages();
    if (swap.Swapchain) ImGui_ImplVulkanH_DestroyWindow(instance, device, &swap, nullptr);
    for (auto& f : flights) f = {};
    uploads = commands = nullptr;
    slot = nextSlot = 0;
    activeTarget = nullptr;
    boundPipeline = nullptr;
    boundMesh = nullptr;
    renderOnly = false;
    swap.AttachmentDesc.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    dirty = true;
    resources.clear();
    retiring.clear();
    if (uploadPool) vkDestroyCommandPool(device, uploadPool, nullptr);
    uploadPool = nullptr;
    for (auto& list : frameBatches) list.clear();
    white = 0;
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
    device = nullptr;
    instance = nullptr;
    messenger = nullptr;
}
}

