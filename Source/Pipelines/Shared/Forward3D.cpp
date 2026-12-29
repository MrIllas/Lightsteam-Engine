#include "Forward3D.h"

#include <algorithm>
#include <cmath>

void Forward3D::PlanPost(const Camera& camera, PostSettings& post, float& exposure, float& preExposure) const
{
	const auto& options = camera.options;
	exposure += post.BlendVolumes(camera.frustum.pos.ptr());
	if (options.physicalCamera && !options.autoExposure)
	{
		// Saturation-based photographic exposure, with Exposure as compensation.
		exposure -= options.EV100() + std::log2(1.2f);
	}
	exposure = std::clamp(exposure, -32.f, 24.f);
	if (options.debugView) return;
	// Reserve highlight headroom before the first FP16 write. Keep automatic
	// metering independent of both the storage scale and exposure compensation.
	if (options.autoExposure) preExposure = Camera::captureScale;
	else if (exposure < -4 || options.physicalCamera)
		preExposure = std::exp2(std::clamp(std::floor(exposure), -12.f, 0.f));
}

void Forward3D::PreparePost(const Camera& camera, const CameraMapping& view, float frameSeconds, bool lens,
	PostSettings& post, Graphics::CameraFinish& finish) const
{
	const int height = finish.temporal ? view.content.height : view.height;
	if (lens) camera.options.ApplyPhysicalLens(post, view.draw, height, frameSeconds);
	// Smooth the display image after tone mapping, at the output resolution.
	finish.displayFxaa = true;
}
