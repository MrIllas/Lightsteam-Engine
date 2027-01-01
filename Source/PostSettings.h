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
	// 0 disables AA, 1 selects FXAA, 2/4 select MSAA.
	int antiAliasing = 1;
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

// What the display pass applies. The defaults leave the picture alone.
struct PostSettings
{
	float exposure = 0;
	bool autoExposure = false;
	float adaptationRate = 3;
	float localExposure = 0;
	bool toneMap = false;
	float bloom = 0;
	float bloomThreshold = 1;
	float temperature = 0, tint = 0;
	float saturation = 1;
	float contrast = 1;
	std::array<float, 3> lift{}, gamma{1, 1, 1}, gain{1, 1, 1};
	std::string gradingLut;
	float lutStrength = 1;
	float depthOfField = 0, focusDistance = 5;
	float motionBlur = 0, grain = 0, lensDistortion = 0, chromaticAberration = 0;
	float vignette = 0;
	float outline = 0;
	int outlineMask = -1;
	float crease = 0;
	int outlineWidth = 1;
	// Authored colors are sRGB. Alpha stays with the scene sample.
	std::array<float, 3> inkColor{};
	int colorLevels = 0;
	std::vector<std::array<float, 3>> palette;
	float dither = 0;
	// Presentation flags belong to the current view, never to the saved asset.
	bool smoothScale = false;
	// Computed per resolve from the snapped lens. Never serialized.
	std::array<float, 2> ditherOffset{};

	bool Enabled() const;
	bool operator==(const PostSettings&) const = default;
};
