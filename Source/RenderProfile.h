#pragma once

#include "Nlohmann/json_fwd.hpp"

// Keep the IDs used by existing scenes, C# scripts and GetSurfaceStyle().
enum class RenderProfile
{
	Inherit = -1,
	Standard = 0,
	Polyx = 5
};

void from_json(const nlohmann::json& value, RenderProfile& profile);
void from_json(const nlohmann::ordered_json& value, RenderProfile& profile);
