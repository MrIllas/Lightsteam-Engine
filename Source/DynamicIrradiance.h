#pragma once

#include "Graphics.h"
#include "MathGeoLib/include/Math/float3.h"
#include "MathGeoLib/include/Math/float4.h"

class SceneLighting;
struct RenderScene;

class DynamicIrradiance
{
public:
	DynamicIrradiance();
	~DynamicIrradiance();
	void Bind(const RenderScene& scene, const SceneLighting& lighting, Graphics::ViewData& view, uint64_t frame);
	double Milliseconds() const { return milliseconds; }
	int Updated() const { return updated; }

private:
	struct Geometry;
	std::unique_ptr<Geometry> geometry;
	std::array<Graphics::IrradianceProbe, Graphics::irradianceCapacity> probes{};
	std::array<uint64_t, Graphics::irradianceCapacity> age{};
	std::array<float4, Graphics::detailVolumeCount> regions{};
	float3 origin = float3::zero;
	float spacing = 0;
	uint64_t lastFrame = UINT64_MAX;
	uint64_t sequence = 0;
	int updated = 0;
	double milliseconds = 0;
};
