#pragma once

#include "Camera.h"

// The Polyx pixel grid: its size, its place in the output and its alignment to the world.
namespace PolyxGrid
{
	void Fit(const Camera& camera, CameraMapping& view);
	// Moves a point to the closest grid corner in the view plane.
	float3 SnapOffset(const CameraMapping& view, float3 position);
	std::array<float, 2> DitherOffset(const CameraMapping& view);
}
