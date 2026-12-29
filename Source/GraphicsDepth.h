#pragma once

#include "Graphics.h"

namespace Graphics
{
	// Internal shader validation for passes with no color attachment.
	Program ReflectDepth(ProgramCode code);

	// Standard 3D only. The prepass never writes the main camera's depth.
	Handle BeginOcclusionDepth(int width, int height, bool captureSurface = false);
	void EndOcclusionDepth();
	Handle FilterOcclusion(Handle depth, const ViewData& view);
	SceneInputs CopyOpaque(bool color, bool depth);
	Handle BuildDepthRange(Handle depth, const ViewData& view);
	void BeginReflection(Handle image, bool preserve);
	void EndReflection();
	uint64_t ShadowRevision();
	bool SupportsHdrLayer(int width, int height);

	// Optional normals, IDs and intact depth at the active layer's logical resolution.
	bool BeginInk();
	void EndInk();
}
