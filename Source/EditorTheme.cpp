#include "EditorTheme.h"
#include "PugiXml/src/pugixml.hpp"

#include <array>
#include <charconv>
#include <string_view>

namespace
{
	constexpr ImVec4 Rgb(unsigned hex, float alpha = 1.0f)
	{
		return {(hex >> 16) / 255.f, ((hex >> 8) & 255) / 255.f, (hex & 255) / 255.f, alpha};
	}

	// Ordered so that neighbors stay distinct with color vision deficiencies.
	constexpr std::array<ImU32, EditorTheme::SeriesColors> darkSeries = {IM_COL32(0x33, 0x8C, 0xED, 255), IM_COL32(0xE7, 0x66, 0x24, 255),
		IM_COL32(0x00, 0xA8, 0x88, 255), IM_COL32(0xD2, 0x8E, 0x05, 255), IM_COL32(0xE2, 0x4D, 0x8B, 255), IM_COL32(0x0A, 0xAC, 0x23, 255),
		IM_COL32(0x98, 0x87, 0xEF, 255), IM_COL32(0xEB, 0x62, 0x63, 255)};
	constexpr std::array<ImU32, EditorTheme::SeriesColors> lightSeries = {IM_COL32(0x25, 0x7D, 0xE0, 255), IM_COL32(0xF4, 0x72, 0x30, 255),
		IM_COL32(0x00, 0xB8, 0x94, 255), IM_COL32(0xF2, 0xA6, 0x00, 255), IM_COL32(0xEE, 0x7F, 0xAC, 255), IM_COL32(0x00, 0x8A, 0x17, 255),
		IM_COL32(0x6A, 0x4C, 0xE2, 255), IM_COL32(0xEC, 0x46, 0x47, 255)};

	void ApplyEmber(ImGuiStyle& style)
	{
		constexpr ImVec4 charcoal = Rgb(0x1C1B1E);
		constexpr ImVec4 panel = Rgb(0x262528);
		constexpr ImVec4 control = Rgb(0x343236);
		constexpr ImVec4 hover = Rgb(0x484145);
		constexpr ImVec4 caramel = Rgb(0x594137);
		constexpr ImVec4 apricot = Rgb(0xECA477);
		constexpr ImVec4 ivory = Rgb(0xEFE9DF);
		constexpr ImVec4 stone = Rgb(0xBDB6B0);

		style.FramePadding = {6, 4};
		style.ItemSpacing = {8, 6};
		style.FrameRounding = 4;
		style.GrabRounding = 4;
		style.PopupRounding = 5;
		style.TabRounding = 4;
		style.TabBarOverlineSize = 2;

		ImVec4* c = style.Colors;
		c[ImGuiCol_Text] = ivory;
		c[ImGuiCol_TextDisabled] = stone;
		c[ImGuiCol_WindowBg] = panel;
		c[ImGuiCol_ChildBg] = Rgb(0x262528, 0);
		c[ImGuiCol_PopupBg] = Rgb(0x2D2B2F);
		c[ImGuiCol_Border] = Rgb(0x423F43);
		c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgCollapsed] = charcoal;
		c[ImGuiCol_TitleBgActive] = panel;
		c[ImGuiCol_MenuBarBg] = charcoal;
		c[ImGuiCol_ScrollbarBg] = charcoal;
		c[ImGuiCol_ScrollbarGrab] = Rgb(0x514D51);
		c[ImGuiCol_ScrollbarGrabHovered] = Rgb(0x71676A);
		c[ImGuiCol_ScrollbarGrabActive] = Rgb(0xA97B65);

		c[ImGuiCol_FrameBg] = charcoal;
		c[ImGuiCol_FrameBgHovered] = Rgb(0x3E3635);
		c[ImGuiCol_FrameBgActive] = caramel;
		c[ImGuiCol_CheckboxSelectedBg] = Rgb(0x334039);
		c[ImGuiCol_CheckMark] = EditorTheme::Success;
		c[ImGuiCol_SliderGrab] = Rgb(0xCC8969);
		c[ImGuiCol_SliderGrabActive] = apricot;
		c[ImGuiCol_Button] = control;
		c[ImGuiCol_Header] = control;
		c[ImGuiCol_ButtonHovered] = c[ImGuiCol_HeaderHovered] = hover;
		c[ImGuiCol_ButtonActive] = c[ImGuiCol_HeaderActive] = Rgb(0x74513F);
		c[ImGuiCol_Separator] = c[ImGuiCol_Border];
		c[ImGuiCol_SeparatorHovered] = Rgb(0xBC8469);
		c[ImGuiCol_SeparatorActive] = apricot;
		c[ImGuiCol_ResizeGrip] = Rgb(0xECA477, .22f);
		c[ImGuiCol_ResizeGripHovered] = Rgb(0xECA477, .7f);
		c[ImGuiCol_ResizeGripActive] = apricot;
		c[ImGuiCol_InputTextCursor] = ivory;

		c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = charcoal;
		c[ImGuiCol_TabHovered] = hover;
		c[ImGuiCol_TabSelected] = control;
		c[ImGuiCol_TabDimmedSelected] = panel;
		c[ImGuiCol_TabSelectedOverline] = apricot;
		c[ImGuiCol_TabDimmedSelectedOverline] = Rgb(0xECA477, .55f);
		c[ImGuiCol_DockingPreview] = Rgb(0xECA477, .5f);
		c[ImGuiCol_DockingEmptyBg] = charcoal;
		c[ImGuiCol_PlotLines] = EditorTheme::Success;
		c[ImGuiCol_PlotHistogram] = apricot;
		c[ImGuiCol_PlotLinesHovered] = c[ImGuiCol_PlotHistogramHovered] = EditorTheme::Warning;
		c[ImGuiCol_TableHeaderBg] = control;
		c[ImGuiCol_TableBorderStrong] = c[ImGuiCol_Border];
		c[ImGuiCol_TableBorderLight] = control;
		c[ImGuiCol_TableRowBgAlt] = Rgb(0xEFE9DF, .04f);
		c[ImGuiCol_TextLink] = apricot;
		c[ImGuiCol_TextSelectedBg] = Rgb(0xECA477, .28f);
		c[ImGuiCol_TreeLines] = c[ImGuiCol_Border];
		c[ImGuiCol_DragDropTarget] = apricot;
		c[ImGuiCol_DragDropTargetBg] = Rgb(0xECA477, .12f);
		c[ImGuiCol_UnsavedMarker] = EditorTheme::Warning;
		c[ImGuiCol_NavCursor] = c[ImGuiCol_NavWindowingHighlight] = apricot;
		c[ImGuiCol_NavWindowingDimBg] = Rgb(0x100F12, .45f);
		c[ImGuiCol_ModalWindowDimBg] = Rgb(0x100F12, .65f);
	}
}

ImU32 EditorTheme::SeriesColor(size_t index, ImGuiCol background)
{
	const ImVec4& color = ImGui::GetStyleColorVec4(background);
	const bool light = color.x + color.y + color.z > 1.5f;
	return (light ? lightSeries : darkSeries)[index];
}

COLORMODE EditorTheme::Load(pugi::xml_node editor)
{
	// A malformed value must not silently select Light mode (zero).
	const std::string_view value = editor.child("ColorMode").attribute("value").as_string();
	int id;
	const char* const end = value.data() + value.size();
	const std::from_chars_result result = std::from_chars(value.data(), end, id);
	if (result.ec != std::errc{} || result.ptr != end || id < LightMode || id > LightsteamEmber)
	{
		return Default;
	}
	return static_cast<COLORMODE>(id);
}

void EditorTheme::Save(pugi::xml_node editor, COLORMODE mode)
{
	pugi::xml_node node = editor.child("ColorMode");
	if (!node)
		node = editor.append_child("ColorMode");
	if (!node.attribute("value"))
		node.append_attribute("value");
	node.attribute("value") = static_cast<int>(mode);
}

void EditorTheme::Apply(COLORMODE mode, ImGuiStyle& style)
{
	// ImGui's presets only change colors. Restore the spacing and rounding too.
	const ImGuiStyle defaults;
	style.FramePadding = defaults.FramePadding;
	style.ItemSpacing = defaults.ItemSpacing;
	style.FrameRounding = defaults.FrameRounding;
	style.GrabRounding = defaults.GrabRounding;
	style.PopupRounding = defaults.PopupRounding;
	style.TabRounding = defaults.TabRounding;
	style.TabBarOverlineSize = defaults.TabBarOverlineSize;

	switch (mode)
	{
		case COLORMODE::LightMode:
			ImGui::StyleColorsLight(&style);
			break;
		case COLORMODE::DarkMode:
			ImGui::StyleColorsDark(&style);
			break;
		case COLORMODE::ClassicMode:
			ImGui::StyleColorsClassic(&style);
			break;
		case COLORMODE::LightsteamEmber:
			ImGui::StyleColorsDark(&style);
			ApplyEmber(style);
			break;
	}
}
