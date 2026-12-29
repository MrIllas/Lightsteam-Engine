#pragma once

#include "Graphics.h"

class Camera;
struct RenderScene;

struct RayHistory
{
	Graphics::Handle output[Graphics::framesInFlight]{};
	uint64_t lastFrame = 0;
	uint32_t lastSlot = 0;
	uint32_t width = 0, height = 0;
	uint32_t lights[4]{};
	uint32_t modes = 0;
	float previous[16]{};
	~RayHistory();
};

namespace Graphics
{
	// Same layout in the ray query shader. The importer provides 8 x 8 RGBA maps.
	struct RayMap
	{
		float color[4], uv[4], parameters[4];
		uint32_t texels[64];
	};

	struct RayInstance
	{
		Handle mesh;
		uint32_t mask;
		float transform[3][4];
		RayMap albedo, emission;
	};

	struct RayParameters
	{
		float inverse[16], previous[16], camera[4], forward[4], ambient[4];
		uint32_t width, height, samples, frame;
		float distance, sunRadius;
		uint32_t flags, history;
		LightData lights[4]{};
		float settings[4][4]{};
	};

	Handle TraceLighting(Handle depth, std::span<const RayInstance> items, RayParameters& parameters, RayHistory& history);
}

namespace RayLighting
{
	bool Requested(const Camera& camera);
	Graphics::Handle Render(Camera& camera, const RenderScene& scene, Graphics::ViewData& view, Graphics::Handle depth);
}
