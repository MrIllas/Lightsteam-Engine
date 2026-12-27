#include "ComponentLight.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "ShaderValue.h"
#include "MathGeoLib/include/Math/MathFunc.h"

#include "ImGui/imgui.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace
{
	constexpr const char* typeNames[] = {"Directional", "Point", "Spot"};

	float ReadNumber(const std::string& name, const nlohmann::ordered_json& value, float minimum, float maximum)
	{
		if (!value.is_number() || !std::isfinite(value.get<float>())) throw std::runtime_error("Light " + name + " must be a number.");
		const auto number = value.get<float>();
		if (number < minimum || number > maximum) throw std::runtime_error("Light " + name + " is out of range.");
		return number;
	}

	float4 ReadColor(const nlohmann::ordered_json& value)
	{
		if (!value.is_array() || value.size() < 3 || value.size() > 4) throw std::runtime_error("Light color must be [red, green, blue].");
		float4 color(0, 0, 0, 1);
		for (int i = 0; i < 3; ++i)
		{
			color[i] = ReadNumber("color", value[i], 0, 1000);
		}
		return color;
	}

	LightType ReadType(const nlohmann::ordered_json& value)
	{
		auto it = value.is_string() ? std::ranges::find(typeNames, value.get<std::string>()) : std::end(typeNames);
		if (it == std::end(typeNames)) throw std::runtime_error("Light type must be Directional, Point or Spot.");
		return LightType(it - typeNames);
	}
}

const char* LightSettings::TypeName(LightType type)
{
	return typeNames[size_t(type)];
}

nlohmann::ordered_json LightSettings::Save() const
{
	return {{"type", TypeName(type)}, {"color", {color.x, color.y, color.z}}, {"intensity", intensity},
		{"range", range}, {"spotAngle", spotAngle}, {"innerSpotAngle", innerSpotAngle},
		{"shadows", shadows}, {"shadowBias", shadow.bias}, {"shadowStrength", shadow.strength},
		{"shadowNormalBias", shadow.normalBias}, {"shadowDistance", shadow.distance},
		{"shadowResolution", shadow.resolution}, {"shadowMask", shadow.mask}, {"shadowFilter", shadow.filtered}};
}

void LightSettings::Set(const std::string& name, const nlohmann::ordered_json& value)
{
	if (name == "type") type = ReadType(value);
	else if (name == "color") color = ReadColor(value);
	else if (name == "intensity") intensity = ReadNumber(name, value, 0, 1e6f);
	else if (name == "shadows") shadows = value.get<bool>();
	else if (name == "shadowBias") shadow.bias = ReadNumber(name, value, 0, .1f);
	else if (name == "shadowStrength") shadow.strength = ReadNumber(name, value, 0, 1);
	else if (name == "shadowNormalBias") shadow.normalBias = ReadNumber(name, value, 0, 1);
	else if (name == "shadowDistance") shadow.distance = ReadNumber(name, value, .1f, 1e6f);
	else if (name == "shadowFilter") shadow.filtered = value.get<bool>();
	else if (name == "shadowMask")
	{
		if (!value.is_number_integer() || value < INT_MIN || value > INT_MAX) throw std::runtime_error("Expected a 32-bit shadow mask.");
		shadow.mask = value.get<int>();
	}
	else if (name == "shadowResolution")
	{
		if (value != 128 && value != 256 && value != 512 && value != 1024)
			throw std::runtime_error("Shadow resolution must be 128, 256, 512 or 1024.");
		shadow.resolution = value.get<int>();
	}
	else if (name == "range") range = ReadNumber(name, value, 0.001f, 1e6f);
	else if (name == "spotAngle")
	{
		spotAngle = ReadNumber(name, value, 1, 179);
		innerSpotAngle = std::min(innerSpotAngle, spotAngle);
	}
	else if (name == "innerSpotAngle") innerSpotAngle = std::min(ReadNumber(name, value, 0, 179), spotAngle);
	else throw std::runtime_error("Unknown light setting '" + name + "'.");
}

void LightSettings::Load(const nlohmann::ordered_json& data)
{
	LightSettings next;
	for (auto& [name, value] : data.items())
	{
		next.Set(name, value);
	}
	*this = next;
}

ComponentLight::ComponentLight(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CO_TYPE::LIGHT;
}

bool ComponentLight::Describe(Graphics::LightData& light, const float4x4* pose) const
{
	auto* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!active || !transform || settings.intensity <= 0) return false;
	const float4x4 world = (pose ? *pose : transform->GetWorldMatrix()).Transposed();
	float3 direction = world.TransformDir(float3(0, 0, 1));
	const float3 position = world.TranslatePart();
	if (!position.IsFinite() || !direction.IsFinite() || direction.LengthSq() <= 0) return false;
	direction.Normalize();

	const float4 color = ShaderValues::ToLinear(settings.color) * settings.intensity;
	light = {{position.x, position.y, position.z, settings.type == LightType::Directional ? 0.f : 1.f},
		{direction.x, direction.y, direction.z, 0}, {color.x, color.y, color.z, settings.range}, {0, 1, 0, 0}};
	if (settings.type == LightType::Spot)
	{
		const float outer = cosf(math::DegToRad(settings.spotAngle) * 0.5f);
		const float inner = cosf(math::DegToRad(settings.innerSpotAngle) * 0.5f);
		light.spot[0] = 1 / std::max(inner - outer, 0.0001f);
		light.spot[1] = -outer * light.spot[0];
	}
	return true;
}

void ComponentLight::UpdateGUI()
{
	int selected = int(settings.type);
	if (ImGui::Combo("Type", &selected, typeNames, IM_ARRAYSIZE(typeNames))) settings.type = LightType(selected);
	ImGui::ColorEdit3("Color", settings.color.ptr());
	ImGui::DragFloat("Intensity", &settings.intensity, 0.02f, 0, 1e6f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	ImGui::Checkbox("Cast shadows", &settings.shadows);
	if (settings.shadows)
	{
		auto& shadow = settings.shadow;
		ImGui::SliderFloat("Shadow strength", &shadow.strength, 0, 1);
		ImGui::DragFloat("Shadow bias", &shadow.bias, .00001f, 0, .1f, "%.5f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::DragFloat("Normal bias", &shadow.normalBias, .001f, 0, 1, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		ImGui::DragFloat("Shadow distance", &shadow.distance, .1f, .1f, 1e6f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
		int resolution = int(std::log2(shadow.resolution)) - 7;
		const char* sizes[] = {"128", "256", "512", "1024"};
		if (ImGui::Combo("Tile size", &resolution, sizes, IM_ARRAYSIZE(sizes))) shadow.resolution = 128 << resolution;
		ImGui::Checkbox("Filter shadows", &shadow.filtered);
		ImGui::InputInt("Caster mask", &shadow.mask);
	}
	if (settings.type == LightType::Directional)
	{
		ImGui::TextWrapped("Shines along the object's forward (Z) axis. Its position has no effect.");
		return;
	}
	ImGui::DragFloat("Range", &settings.range, 0.1f, 0.001f, 1e6f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
	if (settings.type != LightType::Spot) return;
	if (ImGui::SliderFloat("Spot angle", &settings.spotAngle, 1, 179, "%.0f deg", ImGuiSliderFlags_AlwaysClamp))
	{
		settings.innerSpotAngle = std::min(settings.innerSpotAngle, settings.spotAngle);
	}
	ImGui::SliderFloat("Inner angle", &settings.innerSpotAngle, 0, settings.spotAngle, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
}

#pragma region Save/Load
nlohmann::ordered_json ComponentLight::SaveUnique(nlohmann::JsonData data)
{
	data.data["Light"] = settings.Save();
	return data.data;
}

void ComponentLight::LoadUnique(nlohmann::JsonData data)
{
	settings.Load(data.data.at("Light"));
}
#pragma endregion
