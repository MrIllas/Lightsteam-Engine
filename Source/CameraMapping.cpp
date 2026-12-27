#include "Camera.h"
#include "CameraAsset.h"
#include "GameConfig.h"
#include "PlayerAPI.h"

#include <algorithm>
#include <cmath>

namespace
{
	double GridCoordinate(float3 point, float3 axis, float pixelSize)
	{
		return (double(point.x) * axis.x + double(point.y) * axis.y + double(point.z) * axis.z) / pixelSize;
	}

	double Nearest(double value)
	{
		return std::floor(value + .5);
	}

	float Pan(double q, int scale)
	{
		if (scale > 0) return float(Nearest(scale * q) / scale - Nearest(q));
		return float(q - Nearest(q));
	}

	void FitLens(Frustum& f, float aspect)
	{
		if (f.type == OrthographicFrustum) f.orthographicWidth = f.orthographicHeight * aspect;
		else f.horizontalFov = 2.f * atanf(tanf(f.verticalFov * .5f) * aspect);
	}

	int Columns(const CameraRect& area, const CameraOptions& settings)
	{
		if (settings.pixelFit == CameraOptions::Fit::Locked) return settings.pixelColumns;
		int scale = (std::min)(area.width, area.height / settings.pixelRows);
		if (settings.pixelFit == CameraOptions::Fit::Adaptive && scale > 0) return (std::min)(8192, area.width / scale);
		double width = double(area.width) * settings.pixelRows / area.height;
		return int(std::clamp(Nearest(width), 1., 8192.));
	}

	// Fit logical texels into a physical output rectangle. Fractional fill crops the source.
	int FitContent(CameraMapping& view, bool fill, float zoom, float2& extent)
	{
		const auto& area = view.output;
		if (fill)
		{
			float scale = (std::max)(float(area.width) / view.columns, float(area.height) / view.rows) * zoom;
			extent = float2(float(area.width) / scale, float(area.height) / scale);
			view.reduced = scale < 1;
			return 0;
		}

		int w = (std::max)(1, int(Nearest(view.columns / zoom)));
		int h = (std::max)(1, int(Nearest(view.rows / zoom)));
		extent = float2(float(w), float(h));
		int scale = (std::min)(area.width / w, area.height / h);
		if (scale > 0)
		{
			w *= scale;
			h *= scale;
		}
		else
		{
			view.reduced = true;
			double shrink = (std::min)(double(area.width) / w, double(area.height) / h);
			w = (std::max)(1, int(Nearest(w * shrink)));
			h = (std::max)(1, int(Nearest(h * shrink)));
		}
		view.content = {area.x + (area.width - w) / 2, area.y + (area.height - h) / 2, w, h};
		return scale;
	}
}

const RenderStyle* Camera::Style() const
{
	if (standardStack) return nullptr;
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

float3 CameraMapping::SnapOffset(float3 position) const
{
	if (!snap) return float3::zero;
	auto right = draw.WorldRight();
	double x = GridCoordinate(position, right, pixelSize);
	double y = GridCoordinate(position, draw.up, pixelSize);
	return (right * float(Nearest(x) - x) + draw.up * float(Nearest(y) - y)) * pixelSize;
}

std::array<float, 2> CameraMapping::DitherOffset() const
{
	// An integer camera step shifts the grid opposite to the eye. Translate
	// Bayer coordinates back to the world grid, including the guard pixels.
	auto phase = [&](float3 axis, int extent, int logical)
	{
		double origin = -(extent - logical) / 2;
		if (snap) origin = Nearest(GridCoordinate(draw.pos, axis, pixelSize)) - extent / 2;
		double offset = std::fmod(origin, 4.);
		return float(offset < 0 ? offset + 4. : offset);
	};
	return {phase(draw.WorldRight(), width, columns), phase(draw.up, height, rows)};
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
	FitLens(view.draw, float(view.width) / view.height);
	view.lens = view.draw;
	if (Profile() != RenderProfile::Polyx) return view;
	const bool orthographic = frustum.type == OrthographicFrustum;
	if (!orthographic && options.texelSplatting) return view;

	view.pixelated = true;
	view.rows = options.pixelRows;
	view.columns = Columns(view.output, options);
	view.snap = orthographic && (options.snapDuringTurns || !Turning());
	bool smooth = orthographic && options.smoothPan;
	int guard = smooth ? 1 : 0;
	// Reserve the combined filter footprint without changing the displayed lens.
	if (options.fxaa) guard += 4;
	const auto& post = EffectivePost();
	if (post.bloom > 0) guard += 4;
	if (post.outline > 0) guard += post.outlineWidth;
	view.width = view.columns + 2 * guard;
	view.height = view.rows + 2 * guard;
	bool fill = options.pixelFit == CameraOptions::Fit::Fill;
	float2 extent;
	int scale = FitContent(view, fill, options.pixelZoom, extent);
	float2 start((view.width - extent.x) * .5f, (view.height - extent.y) * .5f);
	if (!fill)
	{
		start.x = floorf(start.x);
		start.y = ceilf(start.y);
	}

	if (frustum.type == OrthographicFrustum)
	{
		view.pixelSize = frustum.orthographicHeight / view.rows;
		view.draw.orthographicWidth = view.pixelSize * view.width;
		view.draw.orthographicHeight = view.pixelSize * view.height;
		view.draw.pos = frustum.pos + view.SnapOffset(frustum.pos);
		auto right = frustum.WorldRight();
		if (smooth && view.snap)
		{
			start.x += Pan(GridCoordinate(frustum.pos, right, view.pixelSize), scale);
			start.y += Pan(GridCoordinate(frustum.pos, frustum.up, view.pixelSize), scale);
		}
		float dx = start.x + .5f * (extent.x - view.width);
		float dy = start.y + .5f * (extent.y - view.height);
		view.lens.pos = view.draw.pos + (right * dx + frustum.up * dy) * view.pixelSize;
		view.lens.orthographicWidth = extent.x * view.pixelSize;
		view.lens.orthographicHeight = extent.y * view.pixelSize;
	}
	else
	{
		// Perspective grids keep a centered principal point without world-space snapping.
		start = float2((view.width - extent.x) * .5f, (view.height - extent.y) * .5f);
		view.draw.verticalFov = 2.f * atanf(tanf(frustum.verticalFov * .5f) * view.height / view.rows);
		FitLens(view.draw, float(view.width) / view.height);
		view.lens.verticalFov = 2.f * atanf(tanf(view.draw.verticalFov * .5f) * extent.y / view.height);
		FitLens(view.lens, extent.x / extent.y);
	}
	view.crop = float4(start.x / view.width, start.y / view.height, extent.x / view.width, extent.y / view.height);
	return view;
}

CameraRect Camera::Presented(Camera& result, int width, int height) const
{
	auto mapping = Mapping(width, height);
	result.CopyView(*this);
	result.frustum = mapping.lens;
	result.position = mapping.lens.pos;
	return mapping.content;
}
