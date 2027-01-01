#include "ComponentCharacterController.h"
#include "Tools/NlohmannUtilities.h"
#include "NumberField.h"

#include "ImGui/imgui.h"

#include <stdexcept>

nlohmann::ordered_json CharacterSettings::Save() const
{
	return {{"center", SettingValues::FromVector(center)}, {"radius", radius}, {"height", height}, {"slopeLimit", slopeLimit},
		{"stepOffset", stepOffset}, {"pushForce", pushForce}};
}

void CharacterSettings::Set(const std::string& name, const nlohmann::ordered_json& value)
{
	using namespace SettingValues;
	if (name == "center")
		center = ToVector(name, value);
	else if (name == "radius")
		radius = ToNumber(name, value, 0.01f, 1000);
	else if (name == "height")
		height = ToNumber(name, value, 0.02f, 1000);
	else if (name == "slopeLimit")
		slopeLimit = ToNumber(name, value, 0, 89);
	else if (name == "stepOffset")
		stepOffset = ToNumber(name, value, 0, 1000);
	else if (name == "pushForce")
		pushForce = ToNumber(name, value, 0, 1e9f);
	else
		throw std::runtime_error("Unknown character setting '" + name + "'. Use center, radius, height, slopeLimit, stepOffset or pushForce.");
}

void CharacterSettings::Load(const nlohmann::ordered_json& data)
{
	CharacterSettings next;
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : data.items())
	{
		const std::string& name = nameEntry.key();
		const nlohmann::ordered_json& value = nameEntry.value();
		next.Set(name, value);
	}
	*this = next;
}

bool CharacterSettings::operator==(const CharacterSettings& other) const
{
	return center.x == other.center.x && center.y == other.center.y && center.z == other.center.z && radius == other.radius &&
		height == other.height && slopeLimit == other.slopeLimit && stepOffset == other.stepOffset && pushForce == other.pushForce;
}

ComponentCharacterController::ComponentCharacterController(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CO_TYPE::CHARACTER_CONTROLLER;
}

void ComponentCharacterController::UpdateGUI()
{
	constexpr ImGuiSliderFlags_ clamp = ImGuiSliderFlags_AlwaysClamp;
	ImGui::DragNumbers("Center", &settings.center.x, 3, 0.01f);
	ImGui::DragNumber("Radius", &settings.radius, 0.01f, 0.01f, 1000, " m", clamp);
	ImGui::DragNumber("Height", &settings.height, 0.01f, 0.02f, 1000, " m", clamp);
	ImGui::SliderFloat("Slope limit", &settings.slopeLimit, 0, 89, "%.0f deg", clamp);
	ImGui::DragNumber("Step height", &settings.stepOffset, 0.01f, 0, 1000, " m", clamp);
	ImGui::DragFloat("Push force", &settings.pushForce, 1, 0, 1e9f, "%.0f N", clamp);
}

#pragma region Save/Load
nlohmann::ordered_json ComponentCharacterController::SaveUnique(nlohmann::JsonData data)
{
	data.data["Character"] = settings.Save();
	return data.data;
}

void ComponentCharacterController::LoadUnique(nlohmann::JsonData data)
{
	settings.Load(data.data.at("Character"));
}
#pragma endregion
