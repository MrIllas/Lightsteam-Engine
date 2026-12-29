#pragma once

#include <array>
#include <string>
#include <vector>

struct StandardQuality
{
	float renderScale = 1;
	bool dynamicResolution = false;
	float minRenderScale = .5f;
	float frameBudget = 16.67f;
	bool temporalUpscaling = false;
	int shadowResolution = 0;
	float shadowDistance = 0;
	// -1 keeps the camera settings. 0 disables AA, 1 selects FXAA, 2/4 select MSAA.
	int antiAliasing = -1;
	float ambientOcclusion = 0;
	float occlusionRadius = .5f;
	int occlusionSamples = 8;
	bool gtao = false;
	float contactShadows = 0;
	float softShadows = 0;
	float screenReflections = 0;
	bool cacheShadows = false;

	void Validate() const;
};

struct GradingVolume
{
	std::array<float, 3> center{};
	float radius = 5, blendDistance = 2, weight = 1;
	float exposure = 0, temperature = 0, tint = 0;
	float contrast = 1, saturation = 1, localExposure = 0;

	bool operator==(const GradingVolume&) const = default;
};

struct PostSettings
{
	float temperature = 0, tint = 0;
	float fogDensity = 0, fogHeight = 0, fogFalloff = .1f;
	std::array<float, 3> fogColor{.7f, .78f, .87f};
	float bloom = 0;
	float bloomThreshold = 1;
	float saturation = 1;
	float contrast = 1;
	float vignette = 0;
	std::array<float, 3> lift{}, gamma{1, 1, 1}, gain{1, 1, 1};
	std::string gradingLut;
	float lutStrength = 1, localExposure = 0;
	float depthOfField = 0, focusDistance = 5;
	float motionBlur = 0, grain = 0, lensDistortion = 0, chromaticAberration = 0;
	std::vector<GradingVolume> gradingVolumes;

	float BlendVolumes(const float* eye);
	float outline = 0;
	float crease = 0;
	int outlineWidth = 1;
	// Authored colors are sRGB. Alpha stays with the scene sample.
	std::array<float, 3> inkColor{};
	int colorLevels = 0;
	int paletteSize = 0;
	std::array<std::array<float, 3>, 16> palette{};
	float dither = 0;
	// Presentation flags belong to the current view, never to the saved asset.
	bool smoothScale = false;
	// Computed per resolve from the snapped lens. Never serialized.
	std::array<float, 2> ditherOffset{};

	bool Enabled() const;
	bool operator==(const PostSettings&) const = default;
};
