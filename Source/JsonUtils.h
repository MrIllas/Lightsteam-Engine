#pragma once

#include <string>

#include "Nlohmann/json.hpp"

#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float3.h"
#include "MathGeoLib/include/Math/float4.h"
#include "MathGeoLib/include/Math/float4x4.h"

namespace nlohmann
{
	struct JsonData
	{
		nlohmann::ordered_json data;

		int GetInt(std::string name);
		void SetInt(std::string name, int value) { data.emplace(name, value); }

		float GetFloat(std::string name);
		void SetFloat(std::string name, float value) { data.emplace(name, value); }

		double GetDouble(std::string name);
		void SetDouble(std::string name, double value) { data.emplace(name, value); }

		std::string GetString(std::string name);
		void SetString(std::string name, std::string value) { data.emplace(name, value); }

		bool GetBool(std::string name);
		void SetBool(std::string name, bool value) { data.emplace(name, value); }

		float2 GetFloat2(std::string name);
		void SetFloat2(std::string name, float2 value);

		float3 GetFloat3(std::string name);
		void SetFloat3(std::string name, float3 value);

		float4 GetFloat4(std::string name);

		void SetFloat4(std::string name, float4 value);

		float4x4 GetFloat4x4(std::string name);

		void SetFloat4x4(std::string name, float4x4 value);

		std::vector<nlohmann::ordered_json> GetJsonVector(std::string name);
	};
}