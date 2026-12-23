#pragma once

#include "ImGui/imgui.h"
#include <cstddef>

namespace pugi
{
	class xml_node;
}

// These values are persisted in each project's Resources/config.xml.
enum COLORMODE
{
	LightMode = 0,
	DarkMode = 1,
	ClassicMode = 2,
	LightsteamEmber = 3
};

namespace EditorTheme
{
	constexpr COLORMODE Default = COLORMODE::LightsteamEmber;
	constexpr ImVec4 Success = ImColor(164, 200, 161).Value;
	constexpr ImVec4 Warning = ImColor(232, 196, 122).Value;
	constexpr ImVec4 Error = ImColor(229, 128, 128).Value;

	COLORMODE Load(pugi::xml_node editor);
	void Save(pugi::xml_node editor, COLORMODE mode);
	void Apply(COLORMODE mode, ImGuiStyle& style);

	// Chart colors that suit the given background. The index must be below SeriesColors.
	constexpr size_t SeriesColors = 8;
	ImU32 SeriesColor(size_t index, ImGuiCol background);
}
