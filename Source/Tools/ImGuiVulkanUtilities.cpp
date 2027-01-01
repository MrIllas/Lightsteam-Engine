// Compile the backend once, unchanged. Its draw buffers require a private
// per-viewport type that the public Vulkan backend has no factory for.
#include "../External/ImGui/imgui_impl_vulkan.cpp"
#include "../Presentation.h"

void Presentation::InstallViewportCallbacks()
{
	ImGuiPlatformIO& io = ImGui::GetPlatformIO();
	io.Renderer_CreateWindow = [](ImGuiViewport* viewport)
	{
		viewport->RendererUserData = IM_NEW(ImGui_ImplVulkan_ViewportData)();
	};
	io.Renderer_DestroyWindow = [](ImGuiViewport* viewport)
	{
		ImGui_ImplVulkanH_Window* window = ImGui_ImplVulkanH_GetWindowDataFromViewport(viewport);
		if (window)
			Destroy(*window);
		if (window && window->Surface)
		{
			vkDestroySurfaceKHR(ImGui_ImplVulkan_GetBackendData()->VulkanInitInfo.Instance, window->Surface, nullptr);
			window->Surface = VK_NULL_HANDLE;
		}
		// WindowOwned stays false. The backend releases just its own draw buffers and storage.
		ImGui_ImplVulkan_DestroyWindow(viewport);
	};
	io.Renderer_SetWindowSize = [](ImGuiViewport* viewport, ImVec2)
	{
		if (ImGui_ImplVulkanH_Window* window = ImGui_ImplVulkanH_GetWindowDataFromViewport(viewport))
		{
			RequestResize(*window);
		}
	};
	io.Renderer_RenderWindow = [](ImGuiViewport* viewport, void*)
	{
		const ImGui_ImplVulkan_InitInfo& info = ImGui_ImplVulkan_GetBackendData()->VulkanInitInfo;
		RenderSecondary(*viewport, info.Instance, info.Queue);
	};
	io.Renderer_SwapBuffers = [](ImGuiViewport* viewport, void*)
	{
		PresentSecondary(*ImGui_ImplVulkanH_GetWindowDataFromViewport(viewport), ImGui_ImplVulkan_GetBackendData()->VulkanInitInfo.Queue);
	};
}
