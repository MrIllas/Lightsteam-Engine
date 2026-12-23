#pragma once
#include "Component.h"

// The settings that scenes, scripts, the Inspector and Ember share. Lengths are in metres before the object's scale.
struct CharacterSettings
{
	float3 center = {0, 0, 0};
	float radius = 0.5f;
	float height = 2;
	// The steepest slope the character can walk on, in degrees.
	float slopeLimit = 45;
	float stepOffset = 0.3f;
	// The largest force that pushes dynamic bodies, in newtons.
	float pushForce = 100;

	nlohmann::ordered_json Save() const;
	// Rejects unknown names and invalid values without changing anything.
	void Set(const std::string& name, const nlohmann::ordered_json& value);
	void Load(const nlohmann::ordered_json& data);
	bool operator==(const CharacterSettings& other) const;
};

class ComponentCharacterController final : public Component
{
public:
	ComponentCharacterController(GameObject* owner, std::string uuid);

	void UpdateGUI() override;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	CharacterSettings settings;
	// The result of the last move. It is never saved.
	bool grounded = false;
	float3 velocity = {0, 0, 0};
};
