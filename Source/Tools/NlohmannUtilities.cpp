#include "NlohmannUtilities.h"

#include <cmath>
#include <stdexcept>

namespace nlohmann
{
	int JsonData::GetInt(std::string name)
	{
		if (data.contains(name))
			return data[name].get<int>();
		else
			return 0;
	}

	float JsonData::GetFloat(std::string name)
	{
		if (data.contains(name))
			return data[name].get<float>();
		else
			return 0.0f;
	}

	std::string JsonData::GetString(std::string name)
	{
		if (data.contains(name))
			return data[name].get<std::string>();
		else
			return "NULL";
	}

	bool JsonData::GetBool(std::string name)
	{
		if (data.contains(name))
			return data[name].get<bool>();
		else
			return false;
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

}

namespace SettingValues
{
	float ToNumber(const std::string& name, const nlohmann::ordered_json& value, float minimum, float maximum)
	{
		if (!value.is_number() || !std::isfinite(value.get<float>()))
			throw std::runtime_error("Setting '" + name + "' must be a number.");
		const float number = value.get<float>();
		if (number < minimum || number > maximum)
			throw std::runtime_error("Setting '" + name + "' is out of range.");
		return number;
	}

	bool ToToggle(const std::string& name, const nlohmann::ordered_json& value)
	{
		if (!value.is_boolean())
			throw std::runtime_error("Setting '" + name + "' must be true or false.");
		return value.get<bool>();
	}

	float3 ToVector(const std::string& name, const nlohmann::ordered_json& value)
	{
		if (!value.is_object() || !value.contains("X") || !value.contains("Y") || !value.contains("Z"))
		{
			throw std::runtime_error("Setting '" + name + "' must have X, Y and Z.");
		}
		constexpr float limit = 3e38f;
		return {ToNumber(name, value.at("X"), -limit, limit), ToNumber(name, value.at("Y"), -limit, limit),
			ToNumber(name, value.at("Z"), -limit, limit)};
	}

	nlohmann::ordered_json FromVector(const float3& value)
	{
		return {{"X", value.x}, {"Y", value.y}, {"Z", value.z}};
	}
}

namespace nlohmann
{
	void JsonData::SetInt(std::string name, int value)
	{
		data.emplace(name, value);
	}

	void JsonData::SetFloat(std::string name, float value)
	{
		data.emplace(name, value);
	}

	void JsonData::SetString(std::string name, std::string value)
	{
		data.emplace(name, value);
	}

	void JsonData::SetBool(std::string name, bool value)
	{
		data.emplace(name, value);
	}
}
