#include "ComponentLight.h"
#include "Tools/NlohmannUtilities.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "ShaderValue.h"
#include "MathGeoLib/include/Math/MathFunc.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace
{
	constexpr const char* typeNames[] = {"Directional", "Point", "Spot", "Area"};

	// Relative blackbody radiance at representative red, green and blue wavelengths.
	// Preserve luminance and make 6500 K neutral in the engine's linear working space.
	float3 Temperature(float kelvin)
	{
		if (kelvin == 0)
			return float3::one;
		auto radiance = [kelvin](float nanometers)
		{
			const float c = 1.438777e7f / nanometers;
			return std::expm1(c / 6500) / std::expm1(c / kelvin);
		};
		const float3 rgb(radiance(610), radiance(550), radiance(460));
		return rgb / rgb.Dot(float3(.2126f, .7152f, .0722f));
	}

	float PeakIntensity(const LightSettings& light)
	{
		if (!light.physicalUnits || light.type == LightType::Directional)
			return light.intensity;
		constexpr float pi = 3.14159265f;
		// Integrate the angular emission profile to convert flux into axial candela.
		if (light.type == LightType::Area)
			return light.intensity / pi;
		if (light.type == LightType::Point)
			return light.intensity / (4 * pi);
		const float outer = cosf(math::DegToRad(light.spotAngle) * .5f);
		const float inner = cosf(math::DegToRad(light.innerSpotAngle) * .5f);
		return light.intensity / (2 * pi * (1 - inner + (inner - outer) / 3));
	}

	float ReadNumber(const std::string& name, const nlohmann::ordered_json& value, float minimum, float maximum)
	{
		if (!value.is_number() || !std::isfinite(value.get<float>()))
			throw std::runtime_error("Light " + name + " must be a number.");
		const float number = value.get<float>();
		if (number < minimum || number > maximum)
			throw std::runtime_error("Light " + name + " is out of range.");
		return number;
	}

	float4 ReadColor(const nlohmann::ordered_json& value)
	{
		if (!value.is_array() || value.size() < 3 || value.size() > 4)
			throw std::runtime_error("Light color must be [red, green, blue].");
		float4 color(0, 0, 0, 1);
		for (int i = 0; i < 3; ++i)
		{
			color[i] = ReadNumber("color", value[i], 0, 1000);
		}
		return color;
	}

	LightType ReadType(const nlohmann::ordered_json& value)
	{
		const char* const* it = value.is_string() ? std::ranges::find(typeNames, value.get<std::string>()) : std::end(typeNames);
		if (it == std::end(typeNames))
			throw std::runtime_error("Light type must be Directional, Point, Spot or Area.");
		return LightType(it - typeNames);
	}
}

const char* LightSettings::TypeName(LightType type)
{
	return typeNames[size_t(type)];
}

nlohmann::ordered_json LightSettings::Save() const
{
	return {{"type", TypeName(type)}, {"color", {color.x, color.y, color.z}}, {"intensity", intensity}, {"physicalUnits", physicalUnits},
		{"kelvin", kelvin}, {"width", width}, {"height", height}, {"range", range}, {"spotAngle", spotAngle},
		{"innerSpotAngle", innerSpotAngle}, {"shadows", shadows}, {"shadowBias", shadow.bias}, {"shadowStrength", shadow.strength},
		{"shadowNormalBias", shadow.normalBias}, {"shadowDistance", shadow.distance}, {"shadowResolution", shadow.resolution},
		{"shadowMask", shadow.mask}, {"shadowFilter", shadow.filtered}};
}

void LightSettings::Set(const std::string& name, const nlohmann::ordered_json& value)
{
	if (name == "type")
		type = ReadType(value);
	else if (name == "color")
		color = ReadColor(value);
	else if (name == "intensity")
		intensity = ReadNumber(name, value, 0, 1e6f);
	else if (name == "physicalUnits")
		physicalUnits = value.get<bool>();
	else if (name == "kelvin")
		kelvin = value == 0 ? 0 : ReadNumber(name, value, 1000, 40000);
	else if (name == "width")
		width = ReadNumber(name, value, .001f, 10000);
	else if (name == "height")
		height = ReadNumber(name, value, .001f, 10000);
	else if (name == "shadows")
		shadows = value.get<bool>();
	else if (name == "shadowBias")
		shadow.bias = ReadNumber(name, value, 0, .1f);
	else if (name == "shadowStrength")
		shadow.strength = ReadNumber(name, value, 0, 1);
	else if (name == "shadowNormalBias")
		shadow.normalBias = ReadNumber(name, value, 0, 1);
	else if (name == "shadowDistance")
		shadow.distance = ReadNumber(name, value, .1f, 1e6f);
	else if (name == "shadowFilter")
		shadow.filtered = value.get<bool>();
	else if (name == "shadowMask")
	{
		if (!value.is_number_integer() || value < INT_MIN || value > INT_MAX)
			throw std::runtime_error("Expected a 32-bit shadow mask.");
		shadow.mask = value.get<int>();
	}
	else if (name == "shadowResolution")
	{
		if (value != 128 && value != 256 && value != 512 && value != 1024)
			throw std::runtime_error("Shadow resolution must be 128, 256, 512 or 1024.");
		shadow.resolution = value.get<int>();
	}
	else if (name == "range")
		range = ReadNumber(name, value, 0.001f, 1e6f);
	else if (name == "spotAngle")
	{
		spotAngle = ReadNumber(name, value, 1, 179);
		innerSpotAngle = std::min(innerSpotAngle, spotAngle);
	}
	else if (name == "innerSpotAngle")
		innerSpotAngle = std::min(ReadNumber(name, value, 0, 179), spotAngle);
	else
		throw std::runtime_error("Unknown light setting '" + name + "'.");
}

void LightSettings::Load(const nlohmann::ordered_json& data)
{
	LightSettings next;
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : data.items())
	{
		const std::string& name = nameEntry.key();
		const nlohmann::ordered_json& value = nameEntry.value();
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
	ComponentTransform* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!active || !transform || settings.intensity <= 0)
		return false;
	const float4x4 world = (pose ? *pose : transform->GetWorldMatrix()).Transposed();
	float3 direction = world.TransformDir(float3(0, 0, 1));
	const float3 position = world.TranslatePart();
	if (!position.IsFinite() || !direction.IsFinite() || direction.LengthSq() <= 0)
		return false;
	direction.Normalize();

	const float3 tint = ShaderValues::ToLinear(settings.color).xyz().Mul(Temperature(settings.kelvin));
	const float3 color = tint * PeakIntensity(settings);
	light = {{position.x, position.y, position.z, settings.type == LightType::Directional ? 0.f : 1.f},
		{direction.x, direction.y, direction.z, 0}, {color.x, color.y, color.z, settings.range}, {0, 1, 0, 0}};
	if (settings.type == LightType::Spot)
	{
		const float outer = cosf(math::DegToRad(settings.spotAngle) * 0.5f);
		const float inner = cosf(math::DegToRad(settings.innerSpotAngle) * 0.5f);
		light.spot[0] = 1 / std::max(inner - outer, 0.0001f);
		light.spot[1] = -outer * light.spot[0];
	}
	else if (settings.type == LightType::Area)
	{
		// Encode roll in the nonzero position flag, keeping the Forward+ record at 64 bytes.
		const float3 axis = fabsf(direction.y) < .99f ? float3::unitY : float3::unitX;
		const float3 u = axis.Cross(direction).Normalized();
		const float3 right = world.TransformDir(float3::unitX);
		light.position[3] = 4 + atan2f(right.Dot(direction.Cross(u)), right.Dot(u));
		light.spot[0] = settings.width;
		light.spot[1] = settings.height;
		light.spot[2] = float(LightType::Area);
	}
	return true;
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
