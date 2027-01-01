#pragma once

#include "Component.h"
#include "TextureLease.h"
#include "MathGeoLib/include/Math/float3.h"

struct RenderScene;

struct PlanarCapture;

class ComponentReflectionProbe : public Component
{
public:
	ComponentReflectionProbe(GameObject* owner, std::string uuid);
	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
	static void Validate(const nlohmann::ordered_json& values);
	void Prepare();
	Graphics::TextureBinding Binding();

	enum class Capture
	{
		Baked,
		Realtime,
		Planar
	};
	Capture capture = Capture::Baked;
	int captureSize = 128;
	int refreshFrames = 1;
	float planeTolerance = .08f;
	float3 normal = float3::unitY;
	std::shared_ptr<struct ProbeCycle> cycle;
	std::string texture;
	float3 extents = {5, 3, 5};
	float fade = 1;
	float intensity = 1;
	int priority = 0;
	float3 center = float3::zero;

private:
	std::unique_ptr<TextureLease> image;
};

namespace ReflectionSet
{
	using Pair = std::array<ComponentReflectionProbe*, 2>;
	Pair Select(const RenderScene& scene, const float3& position, const PlanarCapture* planar = nullptr, bool live = true,
		const float3* halfSize = nullptr);
	Graphics::ReflectionMaps Bind(const Pair& probes, Graphics::ViewData& view, const PlanarCapture* planar = nullptr, bool live = true);
}
