#pragma once

#include "../../Graphics.h"

class Camera;
struct RenderScene;

struct RayHistory
{
	Graphics::Handle output[Graphics::framesInFlight]{};
	uint64_t lastFrame = 0;
	// Borrowed only for the current view, after its motion pass has completed.
	Graphics::Handle vectors = 0;
	float jitter[2]{};
	uint32_t lastSlot = 0;
	uint32_t width = 0, height = 0;
	uint64_t lightingSignature = 0;
	uint32_t modes = 0;
	float previous[16]{};
	~RayHistory();
};

namespace Graphics
{
	// Small fallback for devices without nonuniform image indexing and overflow textures.
	struct RayMap
	{
		float color[4], uv[4], parameters[4];
		uint32_t texels[64];
	};

	struct RaySurfaceDraw
	{
		Handle mesh;
		MaterialBinding material;
		ObjectData object;
	};

	struct RayInstance
	{
		Handle mesh;
		uint32_t mask;
		uint32_t surface = unused;
		float transform[3][4];
		Handle textures[3];
		RayMap albedo, emission, factors;
	};

	struct RayParameters
	{
		float inverse[16], previous[16], camera[4], forward[4], ambient[4];
		uint32_t width, height, samples, frame;
		float distance, sunRadius;
		uint32_t flags, history;
		uint32_t lightCount, sunIndex, captureSurface, useMotion;
		float jitterDelta[4];
		float worldSky[4], cloudLayer[4];
		LightData lights[maxLights]{};
		float settings[maxLights][4]{};
	};

	bool RayTexturesSupported();
	bool RaySurfacesSupported();
	Handle TraceLighting(Handle depth, std::span<const RayInstance> items, std::span<const RaySurfaceDraw> surfaces, RayParameters& parameters,
		RayHistory& history);
}

namespace RayLighting
{
	bool Requested(const Camera& camera);
	Graphics::Handle Render(Camera& camera, const RenderScene& scene, Graphics::ViewData& view, Graphics::Handle depth);
}
