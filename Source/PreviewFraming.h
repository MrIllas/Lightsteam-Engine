#pragma once

#include "MathGeoLib/include/Geometry/AABB.h"

// The view of a model in a Library or Vault tile. It keeps one scale while a take plays.
struct PreviewFraming
{
	static constexpr float yaw = .55f;
	static constexpr float pitch = .34f;
	// The share of the tile that the longest side covers.
	static constexpr float fill = .63f;
	// A quarter into the take shows more than its first pose.
	static constexpr float still = .25f;

	static PreviewFraming Of(const AABB& bounds);

	float3 center = float3::zero;
	float span = 0;
};
