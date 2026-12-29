#pragma once

#include "Graphics.h"
#include "MathGeoLib/include/Math/float3.h"

class Camera;
class ComponentReflectionProbe;
struct RenderScene;

struct ProbeCycle
{
	~ProbeCycle();
	Graphics::Handle ready = 0, staging = 0;
	uint64_t last = 0, used = 0;
	int face = 0, size = 0;
	float3 center = float3::zero, readyCenter = float3::zero;
};

struct PlanarCapture
{
	~PlanarCapture();
	Graphics::Handle image = 0;
	uint64_t used = 0;
	int size = 0;
	const ComponentReflectionProbe* probe = nullptr;
	float projection[16]{};
};

namespace LiveReflections
{
	void Update(Camera& camera, const RenderScene& scene);
	void RetireInactive();
}
