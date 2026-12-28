#pragma once
#include <cstdint>

enum class TextureWrap : uint8_t
{
	Repeat,
	Clamp,
	Mirror
};

// Imported minification and mip filtering can differ from magnification.
// MatchPointFilter preserves the existing texture inspector's point/linear behavior.
enum class MinFilter : uint8_t
{
	MatchPointFilter,
	PointMipPoint,
	LinearMipPoint,
	PointMipLinear,
	LinearMipLinear
};

struct TextureSampling
{
	TextureWrap wrapU = TextureWrap::Repeat;
	TextureWrap wrapV = TextureWrap::Repeat;
	MinFilter minFilter = MinFilter::MatchPointFilter;
	bool anisotropic = false;
	bool operator==(const TextureSampling&) const = default;
};
