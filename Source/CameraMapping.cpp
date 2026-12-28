#include "Camera.h"
#include "CameraAsset.h"
#include "GameConfig.h"
#include "RenderPipeline.h"
#include "PlayerAPI.h"

#include <algorithm>
#include <cmath>

const RenderStyle* Camera::Style() const
{
	const auto& id = options.profileAsset.empty() && options.profile == RenderProfile::Inherit ?
		PlayerAPI::GetSettings().renderProfileAsset : options.profileAsset;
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
	if (Profile() != RenderProfile::Standard) return {};
	auto quality = options.overrideQuality ? options.standardQuality : PlayerAPI::GetSettings().standardQuality;
	// Shared output depth requires native resolution, but shadow limits and
	// ambient occlusion still apply independently to the surfaces of each view.
	if (standardStack)
	{
		quality.renderScale = 1;
		quality.antiAliasing = 0;
	}
	return quality;
}

const PostSettings& Camera::EffectivePost() const
{
	if (!options.overridePost)
	{
		if (auto* style = Style()) return style->post;
	}
	return options.post;
}

RenderProfile Camera::Profile() const
{
	if (standardStack) return RenderProfile::Standard;
	if (options.profile != RenderProfile::Inherit) return options.profile;
	const auto* style = Style();
	return style && style->profile != RenderProfile::Inherit ? style->profile : ProjectRenderProfile();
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
	RenderPipeline::For(Profile()).MapView(*this, view);
	if (!view.pixelated && !standardStack && Profile() == RenderProfile::Standard)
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
