#include "ComponentRigidbody.h"
#include "Tools/NlohmannUtilities.h"
#include "NumberField.h"
#include "GameObject.h"

#include "ImGui/imgui.h"

#include <cfloat>
#include <stdexcept>

nlohmann::ordered_json RigidbodySettings::Save() const
{
	return {{"mass", mass}, {"linearDamping", linearDamping}, {"angularDamping", angularDamping}, {"useGravity", useGravity},
		{"isKinematic", isKinematic}, {"interpolate", interpolate}, {"continuous", continuous}, {"constraints", constraints}};
}

void RigidbodySettings::Set(const std::string& name, const nlohmann::ordered_json& value)
{
	using namespace SettingValues;
	if (name == "mass")
		mass = ToNumber(name, value, 0.0001f, 1e9f);
	else if (name == "linearDamping")
		linearDamping = ToNumber(name, value, 0, 1000);
	else if (name == "angularDamping")
		angularDamping = ToNumber(name, value, 0, 1000);
	else if (name == "useGravity")
		useGravity = ToToggle(name, value);
	else if (name == "isKinematic")
		isKinematic = ToToggle(name, value);
	else if (name == "interpolate")
		interpolate = ToToggle(name, value);
	else if (name == "continuous")
		continuous = ToToggle(name, value);
	else if (name == "constraints")
	{
		if (!value.is_number_integer() || value < 0 || value > RigidbodyLocks::All)
			throw std::runtime_error("Rigidbody constraints must be 0 to 63.");
		constraints = value;
	}
	else
	{
		throw std::runtime_error("Unknown rigidbody setting '" + name +
			"'. Use mass, linearDamping, angularDamping, useGravity, "
			"isKinematic, interpolate, continuous or constraints.");
	}
}

void RigidbodySettings::Load(const nlohmann::ordered_json& data)
{
	RigidbodySettings next;
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : data.items())
	{
		const std::string& name = nameEntry.key();
		const nlohmann::ordered_json& value = nameEntry.value();
		next.Set(name, value);
	}
	*this = next;
}

void RigidbodyMotion::ClearRequests()
{
	force = torque = angularAcceleration = impulse = angularImpulse = float3::zero;
	velocityChanged = sleepChanged = moves = turns = false;
}

ComponentRigidbody::ComponentRigidbody(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CO_TYPE::RIGIDBODY;
}

void ComponentRigidbody::UpdateGUI()
{
	constexpr ImGuiSliderFlags_ clamp = ImGuiSliderFlags_AlwaysClamp;
	if (owner->GetComponent(CHARACTER_CONTROLLER))
		ImGui::TextWrapped("The Character Controller moves this object, so its Rigidbody has no effect.");
	ImGui::DragNumber("Mass", &settings.mass, 0.05f, 0.0001f, 1e9f, " kg", clamp);
	ImGui::DragNumber("Linear damping", &settings.linearDamping, 0.01f, 0, 1000, "", clamp);
	ImGui::DragNumber("Angular damping", &settings.angularDamping, 0.01f, 0, 1000, "", clamp);
	ImGui::Checkbox("Use gravity", &settings.useGravity);
	ImGui::Checkbox("Kinematic", &settings.isKinematic);
	ImGui::SetItemTooltip("Only scripts move this body. It pushes other bodies but nothing pushes it.");
	ImGui::Checkbox("Interpolate", &settings.interpolate);
	ImGui::SetItemTooltip("Smooths the visible motion between physics steps.");
	ImGui::Checkbox("Continuous collision", &settings.continuous);
	ImGui::SetItemTooltip("Stops fast bodies from passing through thin colliders.");
	ImGui::TextUnformatted("Freeze position");
	for (int i = 0; i < 6; ++i)
	{
		if (i == 3)
			ImGui::TextUnformatted("Freeze rotation");
		ImGui::SameLine();
		ImGui::PushID(i);
		ImGui::CheckboxFlags(i % 3 == 0 ? "X" : i % 3 == 1 ? "Y" : "Z", &settings.constraints, 1 << i);
		ImGui::PopID();
	}
}

#pragma region Save/Load
nlohmann::ordered_json ComponentRigidbody::SaveUnique(nlohmann::JsonData data)
{
	data.data["Rigidbody"] = settings.Save();
	return data.data;
}

void ComponentRigidbody::LoadUnique(nlohmann::JsonData data)
{
	settings.Load(data.data.at("Rigidbody"));
}
#pragma endregion
