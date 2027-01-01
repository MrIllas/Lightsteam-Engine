#include "Presentation.h"
#include "RenderTrace.h"
#include <vector>
#include <algorithm>
#include <map>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <utility>
#include <memory>

namespace Presentation
{
	namespace
	{
		VkDevice device;
		uint32_t family;
		bool maintenance;
		void Checked(VkResult result, const char* operation)
		{
			if (result != VK_SUCCESS)
			{
				throw std::runtime_error(std::string(operation) + " failed with VkResult " + std::to_string(result));
			}
		}

		// Publish a Vulkan output handle only after success, even on partial construction.
		template<class T, class Info, class CreateFunction> void Create(T& dest, const Info& info, CreateFunction fn, const char* name)
		{
			T value{};
			Checked(fn(device, &info, nullptr, &value), name);
			dest = value;
		}
		struct ImageState
		{
			VkFence presentFence{};
			bool enqueued{};
		};
		struct Generation
		{
			VkSwapchainKHR chain{};
			std::vector<ImageState> images;
			std::vector<VkSemaphore> signals;
			~Generation()
			{
				for (Presentation::ImageState& image : images)
				{
					if (maintenance && image.enqueued)
					{
						VkResult result = vkWaitForFences(device, 1, &image.presentFence, VK_TRUE, UINT64_MAX);
						if (result != VK_SUCCESS)
							fprintf(stderr, "vkWaitForFences(present) failed %d\n", result);
					}
					vkDestroyFence(device, image.presentFence, nullptr);
				}
				for (VkSemaphore signal : signals)
				{
					vkDestroySemaphore(device, signal, nullptr);
				}
				vkDestroySwapchainKHR(device, chain, nullptr);
			}
		};
		struct Surface
		{
			std::unique_ptr<Generation> active;
			std::vector<std::unique_ptr<Generation>> previous;
			std::vector<VkFence> acquireOwners;
			VkFence proof{};
			bool secondary{}, resizePending{}, submitted{};
			~Surface()
			{
				vkDestroyFence(device, proof, nullptr);
			}
		};
		std::map<Window*, Surface> surfaces;

		void ReleaseRendering(Window& w)
		{
			for (ImGui_ImplVulkanH_Frame& f : w.Frames)
			{
				vkDestroyFramebuffer(device, f.Framebuffer, nullptr);
				vkDestroyImageView(device, f.BackbufferView, nullptr);
				vkDestroyCommandPool(device, f.CommandPool, nullptr);
				vkDestroyFence(device, f.Fence, nullptr);
			}
			for (ImGui_ImplVulkanH_FrameSemaphores& s : w.FrameSemaphores)
			{
				vkDestroySemaphore(device, s.ImageAcquiredSemaphore, nullptr);
			}
			vkDestroyRenderPass(device, w.RenderPass, nullptr);
			w.RenderPass = nullptr;
			w.Frames.clear();
			w.FrameSemaphores.clear();
			w.Swapchain = nullptr;
			w.ImageCount = w.SemaphoreCount = w.FrameIndex = w.SemaphoreIndex = 0;
		}

		std::vector<VkImage> Backbuffers(VkSwapchainKHR chain, uint32_t minimum)
		{
			for (int retry = 0; retry < 4; ++retry)
			{
				uint32_t count = 0;
				VkResult r = vkGetSwapchainImagesKHR(device, chain, &count, nullptr);
				if (r == VK_INCOMPLETE)
					continue;
				Checked(r, "vkGetSwapchainImagesKHR(count)");
				if (count < minimum || count > 65536)
					throw std::runtime_error("Invalid swapchain image count");
				std::vector<VkImage> images(count);
				r = vkGetSwapchainImagesKHR(device, chain, &count, images.data());
				if (r == VK_INCOMPLETE)
					continue;
				Checked(r, "vkGetSwapchainImagesKHR(images)");
				if (count < minimum)
					throw std::runtime_error("Swapchain has too few images");
				images.resize(count);
				return images;
			}
			throw std::runtime_error("vkGetSwapchainImagesKHR repeatedly returned VK_INCOMPLETE");
		}
	}

	void Configure(VkDevice d, uint32_t q, bool enabled)
	{
		device = d;
		family = q;
		maintenance = enabled;
	}

	void CreateSlot(Frame& frame, VkSemaphore& acquire)
	{
		VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
		pool.queueFamilyIndex = family;
		Create(frame.CommandPool, pool, vkCreateCommandPool, "vkCreateCommandPool(slot)");
		VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
		alloc.commandPool = frame.CommandPool;
		alloc.commandBufferCount = 1;
		Checked(vkAllocateCommandBuffers(device, &alloc, &frame.CommandBuffer), "vkAllocateCommandBuffers(slot)");
		VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
		fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		Create(frame.Fence, fence, vkCreateFence, "vkCreateFence(slot)");
		VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
		Create(acquire, sem, vkCreateSemaphore, "vkCreateSemaphore(acquire)");
	}
	void ReleaseSlot(Frame& frame, VkSemaphore& acquire) noexcept
	{
		if (frame.CommandPool)
			vkDestroyCommandPool(device, frame.CommandPool, nullptr);
		if (frame.Fence)
			vkDestroyFence(device, frame.Fence, nullptr);
		if (acquire)
			vkDestroySemaphore(device, acquire, nullptr);
		frame = {};
		acquire = nullptr;
	}

	void Replace(Window& w, VkSwapchainCreateInfoKHR info, bool secondary)
	{
		Presentation::Surface& s = surfaces[&w];
		s.secondary = secondary;
		if (s.active)
		{
			Checked(vkDeviceWaitIdle(device), "vkDeviceWaitIdle(rebuild)");
			if (s.previous.size() >= 16)
				throw std::runtime_error("Presentation stalled across 16 generations");
			info.oldSwapchain = s.active->chain;
			ReleaseRendering(w);
			s.previous.push_back(std::move(s.active));
		}
		// Passing oldSwapchain retires it even on failure. Never restore the old active record.
		s.active = std::make_unique<Generation>();
		Presentation::Generation& g = *s.active;
		Create(g.chain, info, vkCreateSwapchainKHR, "vkCreateSwapchainKHR");
		if (maintenance)
			s.previous.clear();
		else if (!s.previous.empty())
		{
			Presentation::Generation& old = *s.previous.back();
			if (std::none_of(old.images.begin(), old.images.end(), [](Presentation::ImageState& image)
			{
				return image.enqueued;
			}))
			{
				s.previous.pop_back();
			}
		}
		std::vector<VkImage> images = Backbuffers(g.chain, info.minImageCount);
		const uint32_t count = uint32_t(images.size());
		g.images.resize(count);
		g.signals.resize(count);
		s.acquireOwners.assign(count, nullptr);
		w.Frames.resize(count, Frame{});
		w.FrameSemaphores.resize(count, ImGui_ImplVulkanH_FrameSemaphores{});
		w.Width = int(info.imageExtent.width);
		w.Height = int(info.imageExtent.height);
		VkAttachmentDescription attachment = w.AttachmentDesc;
		attachment.format = info.imageFormat;
		VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
		VkSubpassDescription sub{};
		sub.colorAttachmentCount = 1;
		sub.pColorAttachments = &ref;
		VkSubpassDependency dependency{VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
		VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
		pass.attachmentCount = pass.subpassCount = pass.dependencyCount = 1;
		pass.pAttachments = &attachment;
		pass.pSubpasses = &sub;
		pass.pDependencies = &dependency;
		Create(w.RenderPass, pass, vkCreateRenderPass, "vkCreateRenderPass(surface)");
		VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
		if (!maintenance && !s.proof)
			Create(s.proof, fence, vkCreateFence, "vkCreateFence(successor)");
		for (uint32_t i = 0; i < count; ++i)
		{
			ImGui_ImplVulkanH_Frame& frame = w.Frames[i];
			frame.Backbuffer = images[i];
			VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
			view.viewType = VK_IMAGE_VIEW_TYPE_2D;
			view.image = images[i];
			view.format = info.imageFormat;
			view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
			Create(frame.BackbufferView, view, vkCreateImageView, "vkCreateImageView(surface)");
			VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
			fb.renderPass = w.RenderPass;
			fb.attachmentCount = fb.layers = 1;
			fb.pAttachments = &frame.BackbufferView;
			fb.width = info.imageExtent.width;
			fb.height = info.imageExtent.height;
			Create(frame.Framebuffer, fb, vkCreateFramebuffer, "vkCreateFramebuffer(surface)");
			VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
			Create(g.signals[i], sem, vkCreateSemaphore, "vkCreateSemaphore(present)");
			w.FrameSemaphores[i].RenderCompleteSemaphore = g.signals[i];
			if (maintenance)
				Create(g.images[i].presentFence, fence, vkCreateFence, "vkCreateFence(present)");
			if (secondary)
				CreateSlot(frame, w.FrameSemaphores[i].ImageAcquiredSemaphore);
		}
		w.Swapchain = g.chain;
		w.ImageCount = w.SemaphoreCount = count;
		if (RenderTrace::enabled)
		{
			fprintf(stderr, "RENDER1 surface secondary=%d retirement=%s predecessors=%zu images=%u\n", secondary,
				maintenance ? "KHR" : "reacquire", s.previous.size(), count);
		}
	}

	VkResult Acquire(Window& w, VkSemaphore semaphore)
	{
		Presentation::Surface& s = surfaces.at(&w);
		if (s.secondary)
		{
			VkFence& owner = s.acquireOwners[w.SemaphoreIndex];
			if (owner)
				Checked(vkWaitForFences(device, 1, &owner, VK_TRUE, UINT64_MAX), "vkWaitForFences(acquire owner)");
			owner = nullptr;
		}
		VkFence proof = s.previous.empty() ? VK_NULL_HANDLE : s.proof;
		VkResult result = vkAcquireNextImageKHR(device, w.Swapchain, 100000000, semaphore, proof, &w.FrameIndex);
		if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
			return result;
		Presentation::ImageState& image = s.active->images.at(w.FrameIndex);
		if (proof)
		{
			Checked(vkWaitForFences(device, 1, &proof, VK_TRUE, UINT64_MAX), "vkWaitForFences(successor)");
			Checked(vkResetFences(device, 1, &proof), "vkResetFences(successor)");
			if (image.enqueued)
				s.previous.clear();
		}
		if (maintenance && image.enqueued)
		{
			Checked(vkWaitForFences(device, 1, &image.presentFence, VK_TRUE, UINT64_MAX), "vkWaitForFences(present)");
			image.enqueued = false;
			Checked(vkResetFences(device, 1, &image.presentFence), "vkResetFences(present)");
		}
		return result;
	}
	void RequestResize(Window& w)
	{
		std::map<ImGui_ImplVulkanH_Window*, Presentation::Surface>::iterator it = surfaces.find(&w);
		if (it != surfaces.end())
			it->second.resizePending = true;
	}

	void RenderSecondary(ImGuiViewport& viewport, VkInstance instance, VkQueue queue)
	{
		ImGui_ImplVulkanH_Window& w = *ImGui_ImplVulkanH_GetWindowDataFromViewport(&viewport);
		Presentation::Surface& s = surfaces[&w];
		s.submitted = false;
		const ImDrawData& data = *viewport.DrawData;
		const int width = int(data.DisplaySize.x * data.FramebufferScale.x + 0.5f);
		const int height = int(data.DisplaySize.y * data.FramebufferScale.y + 0.5f);
		if (width <= 0 || height <= 0)
			return;

		// Defer all fallible work until ImGui has registered the platform window for cleanup.
		if (!w.Surface)
		{
			ImU64 surface{};
			int (*createSurface)(ImGuiViewport*, uint64_t, const void*, uint64_t*) = ImGui::GetPlatformIO().Platform_CreateVkSurface;
			if (!createSurface || createSurface(&viewport, ImU64(instance), nullptr, &surface) != VK_SUCCESS || !surface)
			{
				throw std::runtime_error("Cannot create detached Vulkan surface");
			}
			w.Surface = VkSurfaceKHR(surface);
		}
		if (!w.Swapchain || s.resizePending)
		{
			w.AttachmentDesc.loadOp =
				(viewport.Flags & ImGuiViewportFlags_NoRendererClear) ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR;
			if (!ResizeSecondary(w, width, height))
				return;
			s.resizePending = false;
		}

		VkSemaphore acquireSignal = w.FrameSemaphores[w.SemaphoreIndex].ImageAcquiredSemaphore;
		VkResult result = Acquire(w, acquireSignal);
		if (result == VK_TIMEOUT || result == VK_NOT_READY)
			return;
		if (result == VK_ERROR_OUT_OF_DATE_KHR)
		{
			s.resizePending = true;
			return;
		}
		if (result == VK_SUBOPTIMAL_KHR)
			s.resizePending = true;
		else
			Checked(result, "vkAcquireNextImageKHR(secondary)");

		ImGui_ImplVulkanH_Frame& frame = w.Frames[w.FrameIndex];
		Checked(vkWaitForFences(device, 1, &frame.Fence, VK_TRUE, UINT64_MAX), "vkWaitForFences(secondary)");
		Checked(vkResetCommandPool(device, frame.CommandPool, 0), "vkResetCommandPool(secondary)");
		VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
		begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		VkCommandBuffer cmd = frame.CommandBuffer;
		Checked(vkBeginCommandBuffer(cmd, &begin), "vkBeginCommandBuffer(secondary)");
		VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
		pass.renderPass = w.RenderPass;
		pass.framebuffer = frame.Framebuffer;
		pass.renderArea.extent = {uint32_t(w.Width), uint32_t(w.Height)};
		w.ClearValue.color.float32[3] = 1.f;
		pass.clearValueCount = 1;
		pass.pClearValues = &w.ClearValue;
		vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
		ImGui_ImplVulkan_RenderDrawData(viewport.DrawData, cmd);
		vkCmdEndRenderPass(cmd);
		Checked(vkEndCommandBuffer(cmd), "vkEndCommandBuffer(secondary)");

		VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
		submit.waitSemaphoreCount = submit.commandBufferCount = submit.signalSemaphoreCount = 1;
		submit.pWaitSemaphores = &acquireSignal;
		submit.pWaitDstStageMask = &stage;
		submit.pCommandBuffers = &cmd;
		submit.pSignalSemaphores = &w.FrameSemaphores[w.FrameIndex].RenderCompleteSemaphore;
		Checked(vkResetFences(device, 1, &frame.Fence), "vkResetFences(secondary)");
		Checked(vkQueueSubmit(queue, 1, &submit, frame.Fence), "vkQueueSubmit(secondary)");
		s.acquireOwners[w.SemaphoreIndex] = frame.Fence;
		s.submitted = true;
	}

	void PresentSecondary(Window& w, VkQueue queue)
	{
		Presentation::Surface& s = surfaces.at(&w);
		if (!s.submitted)
			return;
		s.submitted = false;
		VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
		info.waitSemaphoreCount = info.swapchainCount = 1;
		info.pWaitSemaphores = &w.FrameSemaphores[w.FrameIndex].RenderCompleteSemaphore;
		info.pSwapchains = &w.Swapchain;
		info.pImageIndices = &w.FrameIndex;
		VkResult result = Present(w, queue, info);
		if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
			s.resizePending = true;
		else
			Checked(result, "vkQueuePresentKHR(secondary)");
		w.SemaphoreIndex = (w.SemaphoreIndex + 1) % w.SemaphoreCount;
	}

	VkResult Present(Window& w, VkQueue queue, VkPresentInfoKHR& info)
	{
		Presentation::ImageState& image = surfaces.at(&w).active->images.at(w.FrameIndex);
		VkSwapchainPresentFenceInfoKHR completion{VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR};
		completion.swapchainCount = 1;
		completion.pFences = &image.presentFence;
		if (maintenance)
			info.pNext = &completion;
		VkResult result = vkQueuePresentKHR(queue, &info);
		image.enqueued =
			result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_SURFACE_LOST_KHR;
		return result;
	}

	void Destroy(Window& w) noexcept
	{
		std::map<ImGui_ImplVulkanH_Window*, Presentation::Surface>::iterator it = surfaces.find(&w);
		if (it == surfaces.end())
			return;
		VkResult result = vkDeviceWaitIdle(device);
		if (RenderTrace::enabled || result != VK_SUCCESS)
		{
			fprintf(stderr, "RENDER1 surface_close secondary=%d retirement=%s idle=%d\n", it->second.secondary,
				maintenance ? "KHR" : "idle_fallback", result);
		}
		ReleaseRendering(w);
		surfaces.erase(it);
	}
}
