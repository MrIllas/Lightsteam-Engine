#pragma once

#include <array>

struct StandardQuality
{
	float renderScale = 1;
	int shadowResolution = 0;
	float shadowDistance = 0;
	// -1 keeps the camera settings. 0 disables AA, 1 selects FXAA, 2/4 select MSAA.
	int antiAliasing = -1;
	float ambientOcclusion = 0;
	float occlusionRadius = .5f;
	int occlusionSamples = 8;

	void Validate() const;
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
