#pragma once
#include "Graphics.h"

// Only the native test harness arms a fault. Device profiles apply to all candidates until shutdown.
namespace Graphics::Test
{
	enum class Fault
	{
		None,
		NoDrawable,
		AcquireOutOfDate,
		AcquireTimeout,
		Submit,
		Tail,
		Readback,
		Invalidate,
		SmallUiPool,
		SmallLightList,
		NoClusterCompute,
		NoMultisampling,
		NoBlockCompression,
		NoDepth,
		SmallViewport,
		LowSamplers,
		NoFormats,
		NoBlit,
		AcquireSuboptimal,
		LinearSampler,
		Window,
		Instance,
		Messenger,
		Surface,
		Device,
		Allocator,
		NearestSampler,
		UiPool,
		UiBackend,
		DepthView,
		UploadBuffer,
		FragmentModule,
		Pipeline,
		AcquireLost,
		PresentLost,
		DeviceLost,
		PresentOutOfDate,
		PresentSuboptimal,
		OldApi,
		NoDynamic,
		NoPresent,
		NoAlpha,
		NoUsage,
		OneImage,
		NoFilter,
		Slot,
		Swapchain,
		Incomplete,
		Pass,
		SecondView,
		Framebuffer,
		Signal,
		Baseline
	};
	bool Take(Fault fault);
	void Inject(Fault fault);
	std::vector<uint32_t> Rgba(Handle texture, uint32_t mip = 0);
	std::vector<float> Radiance(Handle texture, uint32_t mip = 0);
	bool IsCompressed(Handle texture);
}
