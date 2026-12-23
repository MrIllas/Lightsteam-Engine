#pragma once
#include "imgui_impl_vulkan.h"

namespace Presentation
{
	using Window = ImGui_ImplVulkanH_Window;
	using Frame = ImGui_ImplVulkanH_Frame;
	void Configure(VkDevice device, uint32_t family, bool maintenance);
	void CreateSlot(Frame&, VkSemaphore&);
	void ReleaseSlot(Frame&, VkSemaphore&) noexcept;
	void Replace(Window&, VkSwapchainCreateInfoKHR, bool secondary);
	void Destroy(Window&) noexcept;
	bool ResizeSecondary(Window&, int width, int height);
	VkResult Acquire(Window&, VkSemaphore);
	VkResult Present(Window&, VkQueue, VkPresentInfoKHR&);
	void InstallViewportCallbacks();
	void RequestResize(Window&);
	void RenderSecondary(ImGuiViewport&, VkInstance, VkQueue);
	void PresentSecondary(Window&, VkQueue);
}
