#pragma once

#include "../../Camera.h"

// The Polyx pixel grid: its size, its place in the output and its alignment to the world.
namespace PolyxGrid
{
	void Fit(const Camera& camera, CameraMapping& view);
	// Moves a position to the nearest cell along the camera axes, with one common pitch in
	// orthographic views. Objects keep snapping when a camera pauses its own to turn.
	float3 MotionOffset(const CameraMapping& view, float3 position);
	std::array<float, 2> DitherOffset(const CameraMapping& view);
}
