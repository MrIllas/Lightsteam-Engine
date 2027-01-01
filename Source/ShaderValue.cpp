#include "ShaderValue.h"
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace
{
	float Linear(float value)
	{
		return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
	}

	float Gamma(float value)
	{
		return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1 / 2.4f) - 0.055f;
	}

	float ReadNumber(const nlohmann::ordered_json& data)
	{
		if (!data.is_number() || !std::isfinite(data.get<float>()))
			throw std::runtime_error("Invalid material value");
		return data.get<float>();
	}
}

bool ShaderValues::Semantic::Accepts(PropertyType property) const
{
	if (type == PropertyType::Float)
		return property == PropertyType::Float || property == PropertyType::Range;
	if (type == PropertyType::Toggle)
		return property == PropertyType::Toggle || property == PropertyType::Float;
	return property == type;
}

std::string ShaderValues::Semantic::Attribute() const
{
	if (name == "color")
		return "BaseColor";
	std::string attribute = name;
	attribute.front() = char(std::toupper(static_cast<unsigned char>(attribute.front())));
	return attribute;
}

const std::vector<ShaderValues::Semantic>& ShaderValues::Semantics()
{
	static const std::vector<ShaderValues::Semantic> slots = []
	{
		std::vector<Semantic> result;
		for (const char* name : {"color", "emission", "sheenColor", "attenuationColor"})
			result.push_back({name, PropertyType::Color});
		for (const char* name : {"metallic", "roughness", "cutoff", "normalScale", "occlusionStrength", "ior", "subsurface", "coat",
				 "coatRoughness", "coatNormalScale", "anisotropy", "anisotropyRotation", "sheen", "sheenRoughness", "transmission", "thickness",
				 "attenuationDistance"})
			result.push_back({name, PropertyType::Float});
		for (const char* name :
			{"vertexColor", "blendCoverage", "useCoatNormal", "useAnisotropyMap", "thicknessMapGreen", "thicknessInModelUnits"})
			result.push_back({name, PropertyType::Toggle});
		for (std::string name : {"albedo", "normalMap", "metallicRoughness", "emissionMap", "occlusionMap", "coatMap", "coatRoughnessMap",
				 "coatNormalMap", "sheenColorMap", "sheenRoughnessMap", "anisotropyMap", "thicknessMap", "transmissionMap"})
		{
			result.push_back({name, PropertyType::Texture});
			result.push_back({name + "UV", PropertyType::Toggle});
			const std::string prefix = name == "albedo" ? "uv" : name;
			result.push_back({prefix + "Transform", PropertyType::Vector});
			result.push_back({prefix + "Rotation", PropertyType::Float});
		}
		return result;
	}();
	return slots;
}

const char* ShaderValues::TypeName(PropertyType type)
{
	constexpr const char* names[] = {"Float", "Range", "Int", "Toggle", "Color", "Vector", "2D"};
	return names[size_t(type)];
}

bool ShaderValues::Accepts(PropertyType type, const ShaderValue& value)
{
	switch (type)
	{
		case PropertyType::Texture:
			return std::holds_alternative<TextureReference>(value);
		case PropertyType::Color:
		case PropertyType::Vector:
			return std::holds_alternative<float4>(value);
		default:
			return std::holds_alternative<float>(value) || std::holds_alternative<int>(value);
	}
}

bool ShaderValues::Equal(const ShaderValue& a, const ShaderValue& b)
{
	return a.index() == b.index() && Write(a) == Write(b);
}

nlohmann::ordered_json ShaderValues::Write(const ShaderValue& value)
{
	if (const float* number = std::get_if<float>(&value))
		return *number;
	if (const int* number = std::get_if<int>(&value))
		return *number;
	if (const TextureReference* texture = std::get_if<TextureReference>(&value))
		return texture->id;
	if (const float4* v = std::get_if<float4>(&value))
		return {v->x, v->y, v->z, v->w};
	nlohmann::ordered_json result = nlohmann::ordered_json::array();
	const float* cells = std::get<float4x4>(value).ptr();
	for (int i = 0; i < 16; ++i)
	{
		result.push_back(cells[i]);
	}
	return result;
}

ShaderValue ShaderValues::Read(const nlohmann::ordered_json& data)
{
	if (data.is_string())
		return TextureReference{data.get<std::string>()};
	if (data.is_number_integer())
	{
		const int64_t number = data.get<int64_t>();
		if (number < INT32_MIN || number > INT32_MAX)
			throw std::runtime_error("Invalid material value");
		return int(number);
	}
	if (data.is_number())
		return ReadNumber(data);
	if (data.is_array() && data.size() == 4)
	{
		return float4(ReadNumber(data[0]), ReadNumber(data[1]), ReadNumber(data[2]), ReadNumber(data[3]));
	}
	if (data.is_array() && data.size() == 16)
	{
		float4x4 matrix;
		for (int i = 0; i < 16; ++i)
		{
			matrix.ptr()[i] = ReadNumber(data[i]);
		}
		return matrix;
	}
	throw std::runtime_error("Invalid material value");
}

float4 ShaderValues::ToLinear(float4 color)
{
	return {Linear(color.x), Linear(color.y), Linear(color.z), color.w};
}

float4 ShaderValues::ToGamma(float4 color)
{
	return {Gamma(color.x), Gamma(color.y), Gamma(color.z), color.w};
}
