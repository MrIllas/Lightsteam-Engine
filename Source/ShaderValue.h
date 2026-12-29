#pragma once
#include "MathGeoLib/include/Math/float4.h"
#include "MathGeoLib/include/Math/float4x4.h"
#include "Nlohmann/json.hpp"
#include <string>
#include <string_view>
#include <variant>
#include <vector>

enum class PropertyType
{
	Float,
	Range,
	Int,
	Toggle,
	Color,
	Vector,
	Texture
};

// The UUID of a texture asset, or white, black, gray or bump.
struct TextureReference
{
	std::string id;
	bool operator==(const TextureReference&) const = default;
};

using ShaderValue = std::variant<float, int, float4, float4x4, TextureReference>;

// One entry in the Properties block of a shader.
struct ShaderProperty
{
	std::string name, label;
	PropertyType type = PropertyType::Float;
	float minimum = 0, maximum = 1;
	ShaderValue initial = 0.f;
	// Standard material role, independent of the HLSL variable name.
	std::string semantic;
};

namespace ShaderValues
{
	struct Semantic
	{
		std::string name;
		PropertyType type;
		bool Accepts(PropertyType property) const;
		std::string Attribute() const;
	};
	const std::vector<Semantic>& Semantics();
	const char* TypeName(PropertyType type);
	bool Accepts(PropertyType type, const ShaderValue& value);
	bool Equal(const ShaderValue& a, const ShaderValue& b);
	nlohmann::ordered_json Write(const ShaderValue& value);
	ShaderValue Read(const nlohmann::ordered_json& data);
	// Colors are authored in sRGB. Shaders calculate in linear light.
	float4 ToLinear(float4 color);
	float4 ToGamma(float4 color);
}
