#include "Camera.h"
#include "CameraAsset.h"
#include "GameConfig.h"
#include "RenderPipeline.h"
#include "PlayerAPI.h"

#include <algorithm>
#include <cmath>

const RenderStyle* Camera::Style() const
{
	const auto& id = options.profileAsset.empty() ?
		PlayerAPI::GetSettings().graphics.Active().postProcessing : options.profileAsset;
	if (id.empty()) return nullptr;
	auto* asset = CameraAsset::Find(id, RESOURCE_TYPE::RENDER_PROFILE);
	if (!asset || asset->GetProjectFile().empty()) return nullptr;
	try
	{
		return &asset->Style();
	}
	catch (const std::exception& error)
	{
		asset->problem = error.what();
		return nullptr;
	}
}

StandardQuality Camera::Quality() const
{
	if (captureReflection)
	{
		StandardQuality capture;
		capture.shadowResolution = captureShadowLimit;
		capture.antiAliasing = 0;
		return capture;
	}
	const auto& graphics = PlayerAPI::GetSettings().graphics;
	if (graphics.pipeline == GraphicsPipeline::Polyx)
	{
		StandardQuality native;
		native.antiAliasing = 0;
		return native;
	}
	auto quality = graphics.Active().quality;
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
	if (lastScaleFrame == frame && frame) return;
	const bool measured = milliseconds > 0 && std::isfinite(milliseconds);
	if (!measured || lastScaleFrame + 1 != frame)
	{
		dynamicScale = 1;
		smoothedTime = 0;
		stableFrames = 0;
	}
	lastScaleFrame = frame;
	if (!measured) return;
	const auto quality = Quality();
	if (!quality.dynamicResolution) return;
	smoothedTime = smoothedTime > 0 ? std::lerp(smoothedTime, milliseconds, .15f) : milliseconds;
	// Hysteresis and quantized steps keep resource reallocations out of ordinary fluctuations.
	if (++stableFrames < 12) return;
	stableFrames = 0;
	if (smoothedTime > quality.frameBudget * 1.06f)
		dynamicScale = (std::max)(quality.minRenderScale, quality.renderScale - .0625f);
	else if (smoothedTime < quality.frameBudget * .87f)
		dynamicScale = (std::min)(1.f, quality.renderScale + .0625f);
}

float PostSettings::BlendVolumes(const float* eye)
{
	float total = 0, coverage = 0, stops = 0;
	float warmth = 0, green = 0, chroma = 0, slope = 0, local = 0;
	for (const auto& volume : gradingVolumes)
	{
		const auto& center = volume.center;
		const float distance = std::hypot(eye[0] - center[0], eye[1] - center[1], eye[2] - center[2]);
		const float outside = (std::max)(0.f, distance - volume.radius);
		if (outside > volume.blendDistance) continue;
		const float t = volume.blendDistance > 0 ? 1 - outside / volume.blendDistance : 1;
		const float w = volume.weight * t * t * (3 - 2 * t);
		total += w;
		coverage += (1 - coverage) * w;
		stops += w * volume.exposure;
		warmth += w * volume.temperature;
		green += w * volume.tint;
		chroma += w * volume.saturation;
		slope += w * volume.contrast;
		local += w * volume.localExposure;
	}
	if (total <= 0) return 0;
	// Normalize intersecting volumes so the result is independent of authoring order.
	temperature = std::lerp(temperature, warmth / total, coverage);
	tint = std::lerp(tint, green / total, coverage);
	saturation = std::lerp(saturation, chroma / total, coverage);
	contrast = std::lerp(contrast, slope / total, coverage);
	localExposure = std::lerp(localExposure, local / total, coverage);
	return stops / total * coverage;
}

const PostSettings& Camera::EffectivePost() const
{
	if (!options.overridePost)
	{
		if (auto* style = Style()) return style->post;
	}
	return options.post;
}

GraphicsPipeline Camera::Pipeline() const
{
	const auto pipeline = ProjectGraphicsPipeline();
	if (sceneView && pipeline == GraphicsPipeline::Polyx) return GraphicsPipeline::Rasterized;
	return pipeline;
}

void Camera::SyncGraphicsProfile()
{
	const auto& id = PlayerAPI::GetSettings().graphics.Active().id;
	if (graphicsProfileId == id) return;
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
	if (lastViewFrame == frame) return;
	float delta = (std::max)(lastFront.DistanceSq(frustum.front), lastUp.DistanceSq(frustum.up));
	// A discontinuity (including a stepped turn) reanchors immediately.
	if (lastViewFrame + 1 != frame || delta > .1f) settleFrames = 0;
	else if (delta > .00000025f) settleFrames = 2;
	else if (settleFrames && delta < .00000001f) --settleFrames;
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
	if (lens.type == OrthographicFrustum) lens.orthographicWidth = lens.orthographicHeight * aspect;
	else lens.horizontalFov = 2.f * atanf(tanf(lens.verticalFov * .5f) * aspect);
}

// Match the point-sampled resolve at the physical output pixel center.
// Screen coordinates start at the top left. Raster reads start at the bottom left.
bool CameraMapping::RasterPixel(float2 point, int& x, int& y) const
{
	float px = point.x - content.x;
	float py = point.y - content.y;
	if (!(px >= 0 && px < content.width && py >= 0 && py < content.height)) return false;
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
	const auto pipeline = Pipeline();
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
	auto mapping = Mapping(width, height);
	result.CopyView(*this);
	result.rasterMapping = mapping;
	result.frustum = mapping.lens;
	result.position = mapping.lens.pos;
	return mapping.content;
}
