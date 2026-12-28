#pragma once

#include "Camera.h"

// The Polyx pixel grid: its size, its place in the output and its alignment to the world.
namespace PolyxGrid
{
	void Fit(const Camera& camera, CameraMapping& view);
	// World-aligned camera axes, with one common pitch in orthographic views.
	float3 SnapOffset(const CameraMapping& view, float3 position);
	// Object motion remains quantized even when a camera pauses snapping to turn.
	float3 MotionOffset(const CameraMapping& view, float3 position);
	std::array<float, 2> DitherOffset(const CameraMapping& view);
}
