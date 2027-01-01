#define NOMINMAX
#include "LightClusters.h"
#include "Camera.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	uint32_t Tile(float position, int pixels)
	{
		return uint32_t(std::clamp(position * .5f + .5f, 0.f, 1.f) * pixels) / 16;
	}

	uint32_t Slice(float z, float nearZ, float farZ, bool ortho)
	{
		z = std::clamp(z, nearZ, farZ);
		float t = (z - nearZ) / (farZ - nearZ);
		if (!ortho)
			t = std::log(z / nearZ) / std::log(farZ / nearZ);
		return std::min(uint32_t(t * 16), 15u);
	}
}

std::vector<uint32_t> LightClusters::Build(const Camera& camera, Graphics::ViewData& view, const std::vector<Graphics::LightData>& lights)
{
	// A short list is cheaper to evaluate directly. Legacy programs always use the view block.
	if (lights.size() <= 8 || camera.drawMode == DrawMode::Unlit)
		return {};
	const CameraLens& lens = camera.frustum;
	const bool ortho = lens.type == OrthographicFrustum;
	const float nearZ = lens.nearPlaneDistance, farZ = lens.farPlaneDistance;
	if (!(farZ > nearZ) || (!ortho && nearZ <= 0))
		return {};
	const int w = int(view.screen[0]), h = int(view.screen[1]);
	if (w <= 0 || h <= 0)
		return {};
	uint32_t columns = (w + 15) / 16, rows = (h + 15) / 16;
	if (columns >= 16384 || rows >= 16384)
		return {};
	view.grid[0] = float(columns);
	view.grid[1] = float(rows);
	view.grid[2] = nearZ;
	view.grid[3] = farZ;
	const float sx = std::abs(view.projection[0]), sy = std::abs(view.projection[5]);
	std::vector<uint32_t> data;
	data.reserve(lights.size() * 20);
	for (const Graphics::LightData& light : lights)
	{
		uint32_t lower = 0, upper = UINT32_MAX;
		if (light.position[3] != 0)
		{
			float3 delta = float3(light.position[0], light.position[1], light.position[2]) - lens.pos;
			float z = delta.Dot(lens.front);
			float r = light.color[3];
			if (z + r < nearZ || z - r > farZ)
				continue;
			// Project the bounding box at both depths. Including the near plane keeps a lamp
			// crossing the eye conservative for transparent and masked surfaces.
			float a = ortho ? 1.f : std::max(z - r, nearZ);
			float b = ortho ? 1.f : std::max(z + r, nearZ);
			float x = delta.Dot(lens.WorldRight()), y = delta.Dot(lens.up);
			float left = std::min((x - r) / a, (x - r) / b) * sx;
			float right = std::max((x + r) / a, (x + r) / b) * sx;
			float bottom = std::min((y - r) / a, (y - r) / b) * sy;
			float top = std::max((y + r) / a, (y + r) / b) * sy;
			if (left > 1 || bottom > 1 || right < -1 || top < -1)
				continue;
			lower = Tile(left, w) | (Tile(bottom, h) << 14) | (Slice(z - r, nearZ, farZ, ortho) << 28);
			upper = Tile(right, w) | (Tile(top, h) << 14) | (Slice(z + r, nearZ, farZ, ortho) << 28);
		}
		size_t index = data.size();
		data.resize(index + 20);
		data[index] = lower;
		data[index + 1] = upper;
		static_assert(sizeof(light) == 64);
		memcpy(data.data() + index + 4, &light, sizeof(light));
	}
	if (data.empty())
	{
		view.grid[0] = 0;
	}
	return data;
}
