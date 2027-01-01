#include "Camera.h"
#include "GameConfig.h"
#include "RenderPipeline.h"
#include "PlayerAPI.h"

#include <algorithm>
#include <cmath>

StandardQuality Camera::Quality() const
{
	if (captureReflection)
	{
		StandardQuality capture;
		capture.shadowResolution = captureShadowLimit;
		capture.antiAliasing = 0;
		return capture;
	}
	const GraphicsSettings& graphics = PlayerAPI::GetSettings().graphics;
	if (graphics.pipeline == GraphicsPipeline::Polyx)
	{
		StandardQuality native;
		native.antiAliasing = 0;
		return native;
	}
	StandardQuality quality = graphics.Active().quality;
	if (quality.dynamicResolution)
		quality.renderScale = (std::min)(quality.renderScale, (std::max)(quality.minRenderScale, dynamicScale));
	// Shared output depth requires native resolution, but shadow limits and
	// ambient occlusion still apply independently to the surfaces of each view.
	if (standardStack)
	{
		quality.renderScale = 1;
		quality.dynamicResolution = false;
		quality.temporalUpscaling = false;
		quality.antiAliasing = 0;
	}
	return quality;
}

void Camera::AdaptResolution(float milliseconds, uint64_t frame)
{
	if (lastScaleFrame == frame && frame)
		return;
	const bool measured = milliseconds > 0 && std::isfinite(milliseconds);
	if (!measured || lastScaleFrame + 1 != frame)
	{
		dynamicScale = 1;
		smoothedTime = 0;
		stableFrames = 0;
	}
	lastScaleFrame = frame;
	if (!measured)
		return;
	const StandardQuality quality = Quality();
	if (!quality.dynamicResolution)
		return;
	smoothedTime = smoothedTime > 0 ? std::lerp(smoothedTime, milliseconds, .15f) : milliseconds;
	// Hysteresis and quantized steps keep resource reallocations out of ordinary fluctuations.
	if (++stableFrames < 12)
		return;
	stableFrames = 0;
	if (smoothedTime > quality.frameBudget * 1.06f)
		dynamicScale = (std::max)(quality.minRenderScale, quality.renderScale - .0625f);
	else if (smoothedTime < quality.frameBudget * .87f)
		dynamicScale = (std::min)(1.f, quality.renderScale + .0625f);
}

GraphicsPipeline Camera::Pipeline() const
{
	const GraphicsPipeline pipeline = ProjectGraphicsPipeline();
	if (sceneView && pipeline == GraphicsPipeline::Polyx)
		return GraphicsPipeline::Rasterized;
	return pipeline;
}

void Camera::SyncGraphicsProfile()
{
	const std::string& id = PlayerAPI::GetSettings().graphics.Active().id;
	if (graphicsProfileId == id)
		return;
	graphicsProfileId = id;
	ResetMotion();
	ResetExposure();
	probe.reset();
	shadowHistory.reset();
	planar.reset();
	lodSelections.clear();
}

void Camera::TrackTurn(uint64_t frame)
{
	if (lastViewFrame == frame)
		return;
	float delta = (std::max)(lastFront.DistanceSq(frustum.front), lastUp.DistanceSq(frustum.up));
	// A discontinuity (including a stepped turn) reanchors immediately.
	if (lastViewFrame + 1 != frame || delta > .1f)
		settleFrames = 0;
	else if (delta > .00000025f)
		settleFrames = 2;
	else if (settleFrames && delta < .00000001f)
		--settleFrames;
	lastFront = frustum.front;
	lastUp = frustum.up;
	lastViewFrame = frame;
}

bool Camera::Turning() const
{
	return settleFrames > 0;
}

void CameraMapping::FitLens(Frustum& lens, float aspect)
{
	if (lens.type == OrthographicFrustum)
		lens.orthographicWidth = lens.orthographicHeight * aspect;
	else
		lens.horizontalFov = 2.f * atanf(tanf(lens.verticalFov * .5f) * aspect);
}

// Match the point-sampled resolve at the physical output pixel center.
// Screen coordinates start at the top left. Raster reads start at the bottom left.
bool CameraMapping::RasterPixel(float2 point, int& x, int& y) const
{
	float px = point.x - content.x;
	float py = point.y - content.y;
	if (!(px >= 0 && px < content.width && py >= 0 && py < content.height))
		return false;
	float u = (floorf(px) + .5f) / content.width;
	float v = 1.f - (floorf(py) + .5f) / content.height;
	x = std::clamp(int((crop.x + u * crop.z) * width), 0, width - 1);
	y = std::clamp(int((crop.y + v * crop.w) * height), 0, height - 1);
	return true;
}

CameraMapping Camera::Mapping(int width, int height) const
{
	CameraMapping view;
	view.output = view.content = options.Viewport(width, height);
	view.width = view.columns = view.output.width;
	view.height = view.rows = view.output.height;
	view.draw = frustum;
	CameraMapping::FitLens(view.draw, float(view.width) / view.height);
	view.lens = view.draw;
	const GraphicsPipeline pipeline = Pipeline();
	RenderPipeline::For(pipeline).MapView(*this, view);
	if (!standardStack && pipeline != GraphicsPipeline::Polyx)
	{
		const float scale = Quality().renderScale;
		view.width = view.columns = (std::max)(1, int(std::round(view.width * scale)));
		view.height = view.rows = (std::max)(1, int(std::round(view.height * scale)));
	}
	return view;
}

CameraRect Camera::Presented(Camera& result, int width, int height) const
{
	CameraMapping mapping = Mapping(width, height);
	result.CopyView(*this);
	result.rasterMapping = mapping;
	result.frustum = mapping.lens;
	result.position = mapping.lens.pos;
	return mapping.content;
}
