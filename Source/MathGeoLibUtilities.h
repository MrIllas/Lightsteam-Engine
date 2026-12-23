#pragma once
#include <Nlohmann/json.hpp>
#include <string_view>

namespace MathGeoLibUtilities
{
	nlohmann::json Evaluate(std::string_view operation, const nlohmann::json& operands);
	bool IsNumericArray(const nlohmann::json& value);
}
