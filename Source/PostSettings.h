#pragma once

#include <array>

struct PostSettings
{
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
	// Computed per resolve from the snapped lens. Never serialized.
	std::array<float, 2> ditherOffset{};

	bool Enabled() const;
	bool operator==(const PostSettings&) const = default;
};
