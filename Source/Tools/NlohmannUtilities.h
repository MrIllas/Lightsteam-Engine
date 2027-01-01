#pragma once

#include <string>
#include <utility>

#include "Nlohmann/json.hpp"

#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float3.h"
#include "MathGeoLib/include/Math/float4.h"
#include "MathGeoLib/include/Math/float4x4.h"

namespace NlohmannUtilities
{
	// The library exposes its item proxy through items(). It also supplies string keys for array indices.
	template<class Json> using Item = decltype(std::declval<Json&>().items().begin());
}

namespace nlohmann
{
	struct JsonData
	{
		nlohmann::ordered_json data;

		int GetInt(std::string name);
		void SetInt(std::string name, int value);

		float GetFloat(std::string name);
		void SetFloat(std::string name, float value);

		std::string GetString(std::string name);
		void SetString(std::string name, std::string value);

		bool GetBool(std::string name);
		void SetBool(std::string name, bool value);

		float3 GetFloat3(std::string name);
		void SetFloat3(std::string name, float3 value);
	};
}

// Readers for component settings that come from scenes, scripts and Ember. They throw on invalid values.
namespace SettingValues
{
	float ToNumber(const std::string& name, const nlohmann::ordered_json& value, float minimum, float maximum);
	bool ToToggle(const std::string& name, const nlohmann::ordered_json& value);
	float3 ToVector(const std::string& name, const nlohmann::ordered_json& value);
	nlohmann::ordered_json FromVector(const float3& value);
}
