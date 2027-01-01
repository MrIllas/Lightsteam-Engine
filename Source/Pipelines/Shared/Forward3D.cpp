#include "Forward3D.h"

#include <algorithm>
#include <cmath>

void Forward3D::PlanPost(const Camera& camera, PostSettings& post, float& preExposure) const
{
	const CameraOptions& options = camera.options;
	if (options.physicalCamera && !post.autoExposure)
	{
		// Saturation-based photographic exposure, with the Exposure effect as compensation.
		post.exposure -= options.EV100() + std::log2(1.2f);
	}
	post.exposure = std::clamp(post.exposure, -32.f, 24.f);
	if (options.debugView)
		return;
	// Reserve highlight headroom before the first FP16 write. Keep automatic
	// metering independent of both the storage scale and exposure compensation.
	if (post.autoExposure)
		preExposure = Camera::captureScale;
	else if (post.exposure < -4 || options.physicalCamera)
		preExposure = std::exp2(std::clamp(std::floor(post.exposure), -12.f, 0.f));
}

void Forward3D::PreparePost(
	const Camera& camera, const CameraMapping& view, float frameSeconds, bool lens, PostSettings& post, Graphics::CameraFinish& finish) const
{
	const int height = finish.temporal ? view.content.height : view.height;
	if (lens)
		camera.options.ApplyPhysicalLens(post, view.draw, height, frameSeconds);
	// Smooth the display image after tone mapping, at the output resolution.
	finish.displayFxaa = true;
}

bool Forward3D::SharesGrid() const
{
	return true;
}
