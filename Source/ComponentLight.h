#pragma once
#include "Component.h"
#include "Graphics.h"
#include "ShadowAtlas.h"

enum class LightType
{
	Directional,
	Point,
	Spot
};

// The settings that scenes, scripts, the Inspector and Ember share.
struct LightSettings
{
	LightType type = LightType::Directional;
	float4 color = {1, 1, 1, 1};
	float intensity = 1;
	float range = 10;
	// Full cone angles in degrees.
	float spotAngle = 45;
	float innerSpotAngle = 30;
	bool shadows = false;
	ShadowSettings shadow;

	nlohmann::ordered_json Save() const;
	// Rejects unknown names and invalid values without changing anything.
	void Set(const std::string& name, const nlohmann::ordered_json& value);
	void Load(const nlohmann::ordered_json& data);
	static const char* TypeName(LightType type);
};

class ComponentLight : public Component
{
public:
	ComponentLight(GameObject* owner, std::string uuid);

	void UpdateGUI() override;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	// Fill the shader data. Returns false for a light that has no effect.
	bool Describe(Graphics::LightData& light, const float4x4* pose = nullptr) const;

	LightSettings settings;
};
