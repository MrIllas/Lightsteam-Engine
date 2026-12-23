#include "ShaderValue.h"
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
		if (!data.is_number() || !std::isfinite(data.get<float>())) throw std::runtime_error("Invalid material value");
		return data.get<float>();
	}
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
		case PropertyType::Texture: return std::holds_alternative<TextureReference>(value);
		case PropertyType::Color:
		case PropertyType::Vector: return std::holds_alternative<float4>(value);
		default: return std::holds_alternative<float>(value) || std::holds_alternative<int>(value);
	}
}

bool ShaderValues::Equal(const ShaderValue& a, const ShaderValue& b)
{
	return a.index() == b.index() && Write(a) == Write(b);
}

nlohmann::ordered_json ShaderValues::Write(const ShaderValue& value)
{
	if (auto number = std::get_if<float>(&value)) return *number;
	if (auto number = std::get_if<int>(&value)) return *number;
	if (auto texture = std::get_if<TextureReference>(&value)) return texture->id;
	if (auto v = std::get_if<float4>(&value)) return {v->x, v->y, v->z, v->w};
	auto result = nlohmann::ordered_json::array();
	const float* cells = std::get<float4x4>(value).ptr();
	for (int i = 0; i < 16; ++i)
	{
		result.push_back(cells[i]);
	}
	return result;
}

ShaderValue ShaderValues::Read(const nlohmann::ordered_json& data)
{
	if (data.is_string()) return TextureReference{data.get<std::string>()};
	if (data.is_number_integer())
	{
		const auto number = data.get<int64_t>();
		if (number < INT32_MIN || number > INT32_MAX) throw std::runtime_error("Invalid material value");
		return int(number);
	}
	if (data.is_number()) return ReadNumber(data);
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
