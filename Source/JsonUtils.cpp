#include "JsonUtils.h"

#include <cmath>
#include <stdexcept>

namespace nlohmann
{
	int JsonData::GetInt(std::string name)
	{
		if (data.contains(name)) return data[name].get<int>();
		else return 0;
	}

	float JsonData::GetFloat(std::string name)
	{
		if (data.contains(name)) return data[name].get<float>();
		else return 0.0f;
	}

	double JsonData::GetDouble(std::string name)
	{
		if (data.contains(name)) return data[name].get<double>();
		else return 0.0;
	}

	std::string JsonData::GetString(std::string name)
	{
		if (data.contains(name)) return data[name].get<std::string>();
		else return "NULL";
	}

	bool JsonData::GetBool(std::string name)
	{
		if (data.contains(name)) return data[name].get<bool>();
		else return false;
	}

	float2 JsonData::GetFloat2(std::string name)
	{
		float2 toReturn(0, 0);
		if (data.contains(name))
		{
			std::vector<float> temp = data[name].get<std::vector<float>>();

			if (temp.size() >= 2)
			{
				toReturn[0] = temp[0];
				toReturn[1] = temp[1];
			}
		}

		return toReturn;
	}

	void JsonData::SetFloat2(std::string name, float2 value)
	{
		nlohmann::json arr;
		arr.push_back(value.At(0));
		arr.push_back(value.At(1));
		data.emplace(name, arr);
	}

	float3 JsonData::GetFloat3(std::string name)
	{
		float3 toReturn(0, 0, 0);
		if (data.contains(name))
		{
			std::vector<float> temp = data[name].get<std::vector<float>>();

			if (temp.size() >= 3)
			{
				toReturn[0] = temp[0];
				toReturn[1] = temp[1];
				toReturn[2] = temp[2];
			}
		}

		return toReturn;
	}

	void JsonData::SetFloat3(std::string name, float3 value)
	{
		nlohmann::json arr;
		arr.push_back(value.At(0));
		arr.push_back(value.At(1));
		arr.push_back(value.At(2));
		data.emplace(name, arr);
	}

	float4 JsonData::GetFloat4(std::string name)
	{
		float4 toReturn(0, 0, 0, 0);
		if (data.contains(name))
		{
			std::vector<float> temp = data[name].get<std::vector<float>>();

			if (temp.size() >= 4)
			{
				toReturn[0] = temp[0];
				toReturn[1] = temp[1];
				toReturn[2] = temp[2];
				toReturn[3] = temp[3];
			}
		}

		return toReturn;
	}

	void JsonData::SetFloat4(std::string name, float4 value)
	{
		nlohmann::json arr;
		arr.push_back(value.At(0));
		arr.push_back(value.At(1));
		arr.push_back(value.At(2));
		arr.push_back(value.At(3));
		data.emplace(name, arr);
	}

	float4x4 JsonData::GetFloat4x4(std::string name)
	{
		float4x4 toReturn(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
		if (data.contains(name))
		{
			std::vector<float> temp = data[name].get<std::vector<float>>();

			if (temp.size() >= 16)
			{
				toReturn[0][0] = temp[0];
				toReturn[0][1] = temp[1];
				toReturn[0][2] = temp[2];
				toReturn[0][3] = temp[3];

				toReturn[1][0] = temp[4];
				toReturn[1][1] = temp[5];
				toReturn[1][2] = temp[6];
				toReturn[1][3] = temp[7];

				toReturn[2][0] = temp[8];
				toReturn[2][1] = temp[9];
				toReturn[2][2] = temp[10];
				toReturn[2][3] = temp[11];

				toReturn[3][0] = temp[12];
				toReturn[3][1] = temp[13];
				toReturn[3][2] = temp[14];
				toReturn[3][3] = temp[15];
			}
		}

		return toReturn;
	}

	void JsonData::SetFloat4x4(std::string name, float4x4 value)
	{
		nlohmann::json arr;
		for (int i = 0; i < 4; ++i)
		{
			for (int k = 0; k < 4; ++k)
			{
				arr.push_back(value.At(i, k));
			}
		}

		data.emplace(name, arr);
	}

	std::vector<nlohmann::ordered_json> JsonData::GetJsonVector(std::string name)
	{
		std::vector<nlohmann::ordered_json> toReturn;

		if (data.contains(name)) toReturn = data[name].get<nlohmann::ordered_json>();
		return toReturn;
	}
}

namespace SettingValues
{
	float ToNumber(const std::string& name, const nlohmann::ordered_json& value, float minimum, float maximum)
	{
		if (!value.is_number() || !std::isfinite(value.get<float>())) throw std::runtime_error("Setting '" + name + "' must be a number.");
		const auto number = value.get<float>();
		if (number < minimum || number > maximum) throw std::runtime_error("Setting '" + name + "' is out of range.");
		return number;
	}

	bool ToToggle(const std::string& name, const nlohmann::ordered_json& value)
	{
		if (!value.is_boolean()) throw std::runtime_error("Setting '" + name + "' must be true or false.");
		return value.get<bool>();
	}

	float3 ToVector(const std::string& name, const nlohmann::ordered_json& value)
	{
		if (!value.is_object() || !value.contains("X") || !value.contains("Y") || !value.contains("Z"))
		{
			throw std::runtime_error("Setting '" + name + "' must have X, Y and Z.");
		}
		constexpr float limit = 3e38f;
		return {ToNumber(name, value.at("X"), -limit, limit), ToNumber(name, value.at("Y"), -limit, limit), ToNumber(name, value.at("Z"), -limit, limit)};
	}

	nlohmann::ordered_json FromVector(const float3& value)
	{
		return {{"X", value.x}, {"Y", value.y}, {"Z", value.z}};
	}
}
