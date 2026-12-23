#include "Presentation.h"
#include "GraphicsTest.h"
#include "RenderTrace.h"
#include <vector>
#include <algorithm>
#include <map>
#include <stdexcept>
#include <utility>
#include <memory>

namespace Presentation {
namespace {
VkDevice device;
uint32_t family;
bool maintenance;
using Graphics::Test::Fault;
void checked(VkResult result, const char* operation)
{
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + " failed with VkResult " + std::to_string(result));
}

// Publish a Vulkan output handle only after success, even on partial construction.
template<class T, class Info, class Create>
void create(T& dest, const Info& info, Create fn, const char* name, Fault fault = Fault::None)
{
    T value{};
    if (fault != Fault::None && Graphics::Test::take(fault)) checked(VK_ERROR_OUT_OF_HOST_MEMORY, name);
    checked(fn(device, &info, nullptr, &value),name);
    dest = value;
}
struct ImageState {
    VkFence presentFence{};
    bool enqueued{};
};
struct Generation {
    VkSwapchainKHR chain{};
    std::vector<ImageState> images;
    std::vector<VkSemaphore> signals;
    ~Generation()
    {
        for (auto& image : images) {
            if (maintenance && image.enqueued) {
                auto result = vkWaitForFences(device,1,&image.presentFence,VK_TRUE,UINT64_MAX);
                if (result != VK_SUCCESS) fprintf(stderr,"vkWaitForFences(present) failed %d\n",result);
            }
            vkDestroyFence(device,image.presentFence,nullptr);
        }
        for (auto signal : signals) vkDestroySemaphore(device,signal,nullptr);
        vkDestroySwapchainKHR(device,chain,nullptr);
    }
};
struct Surface {
    std::unique_ptr<Generation> active;
    std::vector<std::unique_ptr<Generation>> previous;
    std::vector<VkFence> acquireOwners;
    VkFence proof{};
    bool secondary{}, resizePending{}, submitted{};
    ~Surface() { vkDestroyFence(device,proof,nullptr); }
};
std::map<Window*,Surface> surfaces;

void releaseRendering(Window& w)
{
    for (auto& f : w.Frames) {
        vkDestroyFramebuffer(device,f.Framebuffer,nullptr);
        vkDestroyImageView(device,f.BackbufferView,nullptr);
        vkDestroyCommandPool(device,f.CommandPool,nullptr);
        vkDestroyFence(device,f.Fence,nullptr);
    }
    for (auto& s : w.FrameSemaphores) vkDestroySemaphore(device,s.ImageAcquiredSemaphore,nullptr);
    vkDestroyRenderPass(device,w.RenderPass,nullptr);
    w.RenderPass = nullptr;
    w.Frames.clear();
    w.FrameSemaphores.clear();
    w.Swapchain = nullptr;
    w.ImageCount = w.SemaphoreCount = w.FrameIndex = w.SemaphoreIndex = 0;
}

std::vector<VkImage> backbuffers(VkSwapchainKHR chain, uint32_t minimum)
{
    for (int retry=0;retry<4;++retry) {
        uint32_t count=0;
        auto r=vkGetSwapchainImagesKHR(device,chain,&count,nullptr);
        if (r==VK_INCOMPLETE) continue;
        checked(r,"vkGetSwapchainImagesKHR(count)");
        if (count < minimum || count > 65536) throw std::runtime_error("Invalid swapchain image count");
        std::vector<VkImage> images(count);
        r=Graphics::Test::take(Fault::Incomplete) ? VK_INCOMPLETE : vkGetSwapchainImagesKHR(device,chain,&count,images.data());
        if (r==VK_INCOMPLETE) continue;
        checked(r,"vkGetSwapchainImagesKHR(images)");
        if (count < minimum) throw std::runtime_error("Swapchain has too few images");
        images.resize(count);
        return images;
    }
    throw std::runtime_error("vkGetSwapchainImagesKHR repeatedly returned VK_INCOMPLETE");
}
}

void configure(VkDevice d, uint32_t q, bool enabled)
{
    device=d;
    family=q;
    maintenance=enabled;
}

void createSlot(Frame& frame, VkSemaphore& acquire)
{
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.queueFamilyIndex=family;
    create(frame.CommandPool,pool,vkCreateCommandPool,"vkCreateCommandPool(slot)",Fault::Slot);
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    alloc.commandPool=frame.CommandPool;
    alloc.commandBufferCount=1;
    checked(vkAllocateCommandBuffers(device,&alloc,&frame.CommandBuffer),"vkAllocateCommandBuffers(slot)");
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fence.flags=VK_FENCE_CREATE_SIGNALED_BIT;
    create(frame.Fence,fence,vkCreateFence,"vkCreateFence(slot)");
    VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    create(acquire,sem,vkCreateSemaphore,"vkCreateSemaphore(acquire)");
}
void releaseSlot(Frame& frame, VkSemaphore& acquire) noexcept
{
    if (frame.CommandPool) vkDestroyCommandPool(device,frame.CommandPool,nullptr);
    if (frame.Fence) vkDestroyFence(device,frame.Fence,nullptr);
    if (acquire) vkDestroySemaphore(device,acquire,nullptr);
    frame={};
    acquire=nullptr;
}

void replace(Window& w, VkSwapchainCreateInfoKHR info, bool secondary)
{
    auto& s=surfaces[&w];
    s.secondary=secondary;
    if (s.active) {
        checked(vkDeviceWaitIdle(device),"vkDeviceWaitIdle(rebuild)");
        if (s.previous.size() >= 16) throw std::runtime_error("Presentation stalled across 16 generations");
        info.oldSwapchain=s.active->chain;
        releaseRendering(w);
        s.previous.push_back(std::move(s.active));
    }
    // Passing oldSwapchain retires it even on failure. Never restore the old active record.
    s.active=std::make_unique<Generation>();
    auto& g=*s.active;
    create(g.chain,info,vkCreateSwapchainKHR,"vkCreateSwapchainKHR",Fault::Swapchain);
    if (maintenance) s.previous.clear();
    else if (!s.previous.empty()) {
        auto& old=*s.previous.back();
        if (std::none_of(old.images.begin(),old.images.end(),[](auto& image){return image.enqueued;}))
            s.previous.pop_back();
    }
    auto images=backbuffers(g.chain,info.minImageCount);
    const auto count=uint32_t(images.size());
    g.images.resize(count);
    g.signals.resize(count);
    s.acquireOwners.assign(count,nullptr);
    w.Frames.resize(count,Frame{});
    w.FrameSemaphores.resize(count,ImGui_ImplVulkanH_FrameSemaphores{});
    w.Width=int(info.imageExtent.width);
    w.Height=int(info.imageExtent.height);
    VkAttachmentDescription attachment=w.AttachmentDesc;
    attachment.format=info.imageFormat;
    VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.colorAttachmentCount=1;
    sub.pColorAttachments=&ref;
    VkSubpassDependency dependency{VK_SUBPASS_EXTERNAL,0,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,0,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
    VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    pass.attachmentCount=pass.subpassCount=pass.dependencyCount=1;
    pass.pAttachments=&attachment;
    pass.pSubpasses=&sub;
    pass.pDependencies=&dependency;
    create(w.RenderPass,pass,vkCreateRenderPass,"vkCreateRenderPass(surface)",Fault::Pass);
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (!maintenance && !s.proof) create(s.proof,fence,vkCreateFence,"vkCreateFence(successor)");
    for (uint32_t i=0;i<count;++i) {
        auto& frame=w.Frames[i];
        frame.Backbuffer=images[i];
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.viewType=VK_IMAGE_VIEW_TYPE_2D;
        view.image=images[i];
        view.format=info.imageFormat;
        view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        create(frame.BackbufferView,view,vkCreateImageView,"vkCreateImageView(surface)",i==1?Fault::SecondView:Fault::None);
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass=w.RenderPass;
        fb.attachmentCount=fb.layers=1;
        fb.pAttachments=&frame.BackbufferView;
        fb.width=info.imageExtent.width;
        fb.height=info.imageExtent.height;
        create(frame.Framebuffer,fb,vkCreateFramebuffer,"vkCreateFramebuffer(surface)",Fault::Framebuffer);
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        create(g.signals[i],sem,vkCreateSemaphore,"vkCreateSemaphore(present)",Fault::Signal);
        w.FrameSemaphores[i].RenderCompleteSemaphore=g.signals[i];
        if (maintenance) create(g.images[i].presentFence,fence,vkCreateFence,"vkCreateFence(present)");
        if (secondary) createSlot(frame,w.FrameSemaphores[i].ImageAcquiredSemaphore);
    }
    w.Swapchain=g.chain;
    w.ImageCount=w.SemaphoreCount=count;
    if (RenderTrace::enabled) fprintf(stderr,"RENDER1 surface secondary=%d retirement=%s predecessors=%zu images=%u\n",
        secondary,maintenance?"KHR":"reacquire",s.previous.size(),count);
}

VkResult acquire(Window& w, VkSemaphore semaphore)
{
    auto& s=surfaces.at(&w);
    if (s.secondary) {
        auto& owner=s.acquireOwners[w.SemaphoreIndex];
        if (owner) checked(vkWaitForFences(device,1,&owner,VK_TRUE,UINT64_MAX),"vkWaitForFences(acquire owner)");
        owner=nullptr;
    }
    VkFence proof=s.previous.empty()?VK_NULL_HANDLE:s.proof;
    auto result=vkAcquireNextImageKHR(device,w.Swapchain,100000000,semaphore,proof,&w.FrameIndex);
    if (result!=VK_SUCCESS && result!=VK_SUBOPTIMAL_KHR) return result;
    auto& image=s.active->images.at(w.FrameIndex);
    if (proof) {
        checked(vkWaitForFences(device,1,&proof,VK_TRUE,UINT64_MAX),"vkWaitForFences(successor)");
        checked(vkResetFences(device,1,&proof),"vkResetFences(successor)");
        if (image.enqueued) s.previous.clear();
    }
    if (maintenance && image.enqueued) {
        checked(vkWaitForFences(device,1,&image.presentFence,VK_TRUE,UINT64_MAX),"vkWaitForFences(present)");
        image.enqueued=false;
        checked(vkResetFences(device,1,&image.presentFence),"vkResetFences(present)");
    }
    return result;
}
void requestResize(Window& w)
{
    auto it=surfaces.find(&w);
    if (it!=surfaces.end()) it->second.resizePending=true;
}

void renderSecondary(ImGuiViewport& viewport, VkInstance instance, VkQueue queue)
{
    auto& w=*ImGui_ImplVulkanH_GetWindowDataFromViewport(&viewport);
    auto& s=surfaces[&w];
    s.submitted=false;
    const auto& data=*viewport.DrawData;
    const int width=int(data.DisplaySize.x*data.FramebufferScale.x+0.5f);
    const int height=int(data.DisplaySize.y*data.FramebufferScale.y+0.5f);
    if (width<=0 || height<=0) return;

    // Defer all fallible work until ImGui has registered the platform window for cleanup.
    if (!w.Surface) {
        ImU64 surface{};
        auto createSurface=ImGui::GetPlatformIO().Platform_CreateVkSurface;
        if (!createSurface || createSurface(&viewport,ImU64(instance),nullptr,&surface)!=VK_SUCCESS || !surface)
            throw std::runtime_error("Cannot create detached Vulkan surface");
        w.Surface=VkSurfaceKHR(surface);
    }
    if (!w.Swapchain || s.resizePending) {
        w.AttachmentDesc.loadOp=(viewport.Flags & ImGuiViewportFlags_NoRendererClear)
            ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR;
        if (!resizeSecondary(w,width,height)) return;
        s.resizePending=false;
    }

    auto acquireSignal=w.FrameSemaphores[w.SemaphoreIndex].ImageAcquiredSemaphore;
    auto result=acquire(w,acquireSignal);
    if (result==VK_TIMEOUT || result==VK_NOT_READY) return;
    if (result==VK_ERROR_OUT_OF_DATE_KHR) { s.resizePending=true; return; }
    if (result==VK_SUBOPTIMAL_KHR) s.resizePending=true;
    else checked(result,"vkAcquireNextImageKHR(secondary)");

    auto& frame=w.Frames[w.FrameIndex];
    checked(vkWaitForFences(device,1,&frame.Fence,VK_TRUE,UINT64_MAX),"vkWaitForFences(secondary)");
    checked(vkResetCommandPool(device,frame.CommandPool,0),"vkResetCommandPool(secondary)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    auto cmd=frame.CommandBuffer;
    checked(vkBeginCommandBuffer(cmd,&begin),"vkBeginCommandBuffer(secondary)");
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass=w.RenderPass;
    pass.framebuffer=frame.Framebuffer;
    pass.renderArea.extent={uint32_t(w.Width),uint32_t(w.Height)};
    w.ClearValue.color.float32[3]=1.f;
    pass.clearValueCount=1;
    pass.pClearValues=&w.ClearValue;
    vkCmdBeginRenderPass(cmd,&pass,VK_SUBPASS_CONTENTS_INLINE);
    ImGui_ImplVulkan_RenderDrawData(viewport.DrawData,cmd);
    vkCmdEndRenderPass(cmd);
    checked(vkEndCommandBuffer(cmd),"vkEndCommandBuffer(secondary)");

    VkPipelineStageFlags stage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount=submit.commandBufferCount=submit.signalSemaphoreCount=1;
    submit.pWaitSemaphores=&acquireSignal;
    submit.pWaitDstStageMask=&stage;
    submit.pCommandBuffers=&cmd;
    submit.pSignalSemaphores=&w.FrameSemaphores[w.FrameIndex].RenderCompleteSemaphore;
    checked(vkResetFences(device,1,&frame.Fence),"vkResetFences(secondary)");
    checked(vkQueueSubmit(queue,1,&submit,frame.Fence),"vkQueueSubmit(secondary)");
    s.acquireOwners[w.SemaphoreIndex]=frame.Fence;
    s.submitted=true;
}

void presentSecondary(Window& w, VkQueue queue)
{
    auto& s=surfaces.at(&w);
    if (!s.submitted) return;
    s.submitted=false;
    VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    info.waitSemaphoreCount=info.swapchainCount=1;
    info.pWaitSemaphores=&w.FrameSemaphores[w.FrameIndex].RenderCompleteSemaphore;
    info.pSwapchains=&w.Swapchain;
    info.pImageIndices=&w.FrameIndex;
    auto result=present(w,queue,info);
    if (result==VK_ERROR_OUT_OF_DATE_KHR || result==VK_SUBOPTIMAL_KHR) s.resizePending=true;
    else checked(result,"vkQueuePresentKHR(secondary)");
    w.SemaphoreIndex=(w.SemaphoreIndex+1)%w.SemaphoreCount;
}

VkResult present(Window& w, VkQueue queue, VkPresentInfoKHR& info)
{
    auto& image=surfaces.at(&w).active->images.at(w.FrameIndex);
    VkSwapchainPresentFenceInfoKHR completion{VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR};
    completion.swapchainCount=1;
    completion.pFences=&image.presentFence;
    if (maintenance) info.pNext=&completion;
    auto result=vkQueuePresentKHR(queue,&info);
    image.enqueued=result==VK_SUCCESS || result==VK_SUBOPTIMAL_KHR ||
        result==VK_ERROR_OUT_OF_DATE_KHR || result==VK_ERROR_SURFACE_LOST_KHR;
    return result;
}

void destroy(Window& w) noexcept
{
    auto it=surfaces.find(&w);
    if (it==surfaces.end()) return;
    auto result=vkDeviceWaitIdle(device);
    if (RenderTrace::enabled || result!=VK_SUCCESS)
        fprintf(stderr,"RENDER1 surface_close secondary=%d retirement=%s idle=%d\n",it->second.secondary,
            maintenance?"KHR":"idle_fallback",result);
    releaseRendering(w);
    surfaces.erase(it);
}
}
