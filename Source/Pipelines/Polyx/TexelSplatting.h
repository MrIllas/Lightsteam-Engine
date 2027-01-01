#pragma once

#include "../../Renderer.h"

class Shader;

namespace TexelSplatting
{
	enum class Status
	{
		Disabled,
		NoDepth,
		Unsupported,
		NoStaticMeshes,
		Captured,
		Reused
	};
	Status State(const Camera& camera);
	// The last draw reprojected the probe.
	bool Active(const Camera& camera);
	float3 Origin(const Camera& camera);
	bool Enabled(const Camera& camera);
	bool Eligible(const RenderItem& item);
	// The atlas belongs to the active frame slot and stays valid until its next capture.
	struct Projection
	{
		Graphics::Handle atlas = 0, quad = 0;
		float uniforms[8]{};
		Graphics::Handle eye = 0;
	};
	Projection Prepare(Camera& owner, Camera& raster, const RenderScene& source, const RenderScene& scene, bool depth);
	void Reproject(const Projection& projection, Shader& shader, const Graphics::ViewData& view);
	void Draw(Camera& owner, Camera& raster, float2 size, const RenderScene& source, const RenderScene& scene,
		const std::vector<size_t>& visible, bool depth);
}
