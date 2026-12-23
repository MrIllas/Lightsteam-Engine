#pragma once
#include "imgui_impl_vulkan.h"

namespace Presentation {
using Window = ImGui_ImplVulkanH_Window;
using Frame = ImGui_ImplVulkanH_Frame;
void configure(VkDevice device, uint32_t family, bool maintenance);
void createSlot(Frame&, VkSemaphore&);
void releaseSlot(Frame&, VkSemaphore&) noexcept;
void replace(Window&, VkSwapchainCreateInfoKHR, bool secondary);
void destroy(Window&) noexcept;
bool resizeSecondary(Window&, int width, int height);
VkResult acquire(Window&, VkSemaphore);
VkResult present(Window&, VkQueue, VkPresentInfoKHR&);
void installViewportCallbacks();
void requestResize(Window&);
void renderSecondary(ImGuiViewport&, VkInstance, VkQueue);
void presentSecondary(Window&, VkQueue);
}
