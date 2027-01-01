#include "PolyxGrid.h"
#include "../../GameConfig.h"
#include "../../PlayerAPI.h"
#include "../../PostProfile.h"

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
		// Match the reference camera's nearest-even rule at half steps.
		const double lower = std::floor(value);
		if (value - lower == .5 && std::fmod(lower, 2.) == 0)
			return lower;
		return std::floor(value + .5);
	}

	float Pan(double q, int scale)
	{
		if (scale > 0)
			return float(Nearest(scale * q) / scale - Nearest(q));
		return float(q - Nearest(q));
	}

	int Columns(const CameraRect& area, const PolyxQuality& settings)
	{
		if (settings.pixelFit == PolyxViewSettings::Fit::Locked)
			return settings.pixelColumns;
		int scale = (std::min)(area.width, area.height / settings.pixelRows);
		if (settings.pixelFit == PolyxViewSettings::Fit::Adaptive && scale > 0)
			return (std::min)(8192, area.width / scale);
		double width = double(area.width) * settings.pixelRows / area.height;
		return int(std::clamp(Nearest(width), 1., 8192.));
	}

	// Fit logical texels into a physical output rectangle. Fractional fill crops the source.
	int FitContent(CameraMapping& view, bool fill, float zoom, float2& extent)
	{
		const CameraRect& area = view.output;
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

float3 PolyxGrid::MotionOffset(const CameraMapping& view, float3 position)
{
	if (!view.snapMotion)
		return float3::zero;
	float pitch = view.pixelSize;
	if (view.pixelSlope > 0)
	{
		// In perspective, preserving eye depth keeps the projected size intact.
		position -= view.draw.pos;
		pitch = view.pixelSlope * position.Dot(view.draw.front);
	}
	if (!(pitch > 0))
		return float3::zero;
	auto correction = [&](float3 axis)
	{
		const double coordinate = GridCoordinate(position, axis, pitch);
		return axis * float((Nearest(coordinate) - coordinate) * pitch);
	};
	float3 offset = correction(view.draw.WorldRight()) + correction(view.draw.up);
	if (view.pixelSlope == 0)
		offset += correction(view.draw.front);
	return offset;
}

std::array<float, 2> PolyxGrid::DitherOffset(const CameraMapping& view)
{
	// An integer camera step shifts the grid opposite to the eye. Translate
	// Bayer coordinates back to the world grid, including the guard pixels.
	auto phase = [&](float3 axis, int extent, int logical)
	{
		double origin = -(extent - logical) / 2;
		if (view.snap)
			origin = Nearest(GridCoordinate(view.draw.pos, axis, view.pixelSize)) - extent / 2;
		double offset = std::fmod(origin, 4.);
		return float(offset < 0 ? offset + 4. : offset);
	};
	return {phase(view.draw.WorldRight(), view.width, view.columns), phase(view.draw.up, view.height, view.rows)};
}

void PolyxGrid::Fit(const Camera& camera, CameraMapping& view)
{
	const CameraLens& frustum = camera.frustum;
	const PolyxViewSettings& settings = camera.options.polyx;
	const PolyxQuality& quality = PlayerAPI::GetSettings().graphics.Active().polyx;
	view.snapMotion = settings.pixelSnapping;
	const bool orthographic = frustum.type == OrthographicFrustum;
	if (!orthographic)
	{
		const int rows = settings.texelSplatting ? view.height : quality.pixelRows;
		view.pixelSlope = 2.f * tanf(frustum.verticalFov * .5f) / rows;
		if (settings.texelSplatting)
			return;
	}

	view.pixelated = true;
	view.rows = quality.pixelRows;
	view.columns = Columns(view.output, quality);
	const bool snapCamera = orthographic && view.snapMotion;
	view.snap = snapCamera && (settings.snapDuringTurns || !camera.Turning());
	const bool smooth = snapCamera && settings.smoothPan;
	int guard = smooth ? 1 : 0;
	// Reserve the combined filter footprint without changing the displayed lens.
	// Cameras without effects keep the same grid, so that they can share one picture in a stack.
	if (camera.effects)
	{
		const PostSettings& post = camera.effects->settings;
		if (post.bloom > 0)
			guard += 4;
		if (post.outline > 0 && post.outlineMask != 0)
			guard += post.outlineWidth;
	}
	view.width = view.columns + 2 * guard;
	view.height = view.rows + 2 * guard;
	bool fill = quality.pixelFit == PolyxQuality::Fit::Fill;
	float2 extent;
	int scale = FitContent(view, fill, settings.pixelZoom, extent);
	float2 start((view.width - extent.x) * .5f, (view.height - extent.y) * .5f);
	if (!fill)
	{
		start.x = floorf(start.x);
		start.y = ceilf(start.y);
	}

	if (orthographic)
	{
		view.pixelSize = frustum.orthographicHeight / view.rows;
		view.draw.orthographicWidth = view.pixelSize * view.width;
		view.draw.orthographicHeight = view.pixelSize * view.height;
		view.draw.pos = frustum.pos;
		if (view.snap)
			view.draw.pos += MotionOffset(view, frustum.pos);
		float3 right = frustum.WorldRight();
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
		CameraMapping::FitLens(view.draw, float(view.width) / view.height);
		view.lens.verticalFov = 2.f * atanf(tanf(view.draw.verticalFov * .5f) * extent.y / view.height);
		CameraMapping::FitLens(view.lens, extent.x / extent.y);
	}
	if (camera.standardStack)
	{
		// Incompatible Preserve overlays share native depth. Retain the game's
		// snapping pitch and presentation lens while drawing directly to it.
		view.content = view.output;
		view.width = view.columns = view.output.width;
		view.height = view.rows = view.output.height;
		view.pixelated = view.reduced = false;
		CameraMapping::FitLens(view.lens, float(view.width) / view.height);
		view.draw = view.lens;
		return;
	}
	view.crop = float4(start.x / view.width, start.y / view.height, extent.x / view.width, extent.y / view.height);
}
