#pragma once

#include <cstdint>
#include <span>

class Camera;
struct RenderScene;
namespace Graphics
{
	struct ViewData;
}

struct ShadowSettings
{
	float bias = .001f;
	float strength = 1;
	float normalBias = .01f;
	float distance = 80;
	int resolution = 512;
	int mask = -1;
	bool filtered = true;
};

struct ShadowRequest
{
	uint32_t id;
	ShadowSettings settings;
};

namespace ShadowAtlas
{
	void Render(Camera& eye, const RenderScene& scene, std::span<const size_t> visible, Graphics::ViewData& view);
}
