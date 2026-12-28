#pragma once

#include "Component.h"
#include "TextureLease.h"
#include "MathGeoLib/include/Math/float3.h"

struct RenderScene;

class ComponentReflectionProbe : public Component
{
public:
	ComponentReflectionProbe(GameObject* owner, std::string uuid);
	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
	static void Validate(const nlohmann::ordered_json& values);
	void Prepare();
	Graphics::TextureBinding Binding();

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
	Pair Select(const RenderScene& scene, const float3& position);
	Graphics::ReflectionMaps Bind(const Pair& probes, Graphics::ViewData& view);
}
