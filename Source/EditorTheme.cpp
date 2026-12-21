#include "EditorTheme.h"
#include "PugiXml/src/pugixml.hpp"

#include <charconv>
#include <string_view>

namespace
{
	constexpr ImVec4 rgb(unsigned hex, float alpha = 1.0f)
	{
		return { (hex >> 16) / 255.f, ((hex >> 8) & 255) / 255.f, (hex & 255) / 255.f, alpha };
	}

	void ApplyEmber(ImGuiStyle& style)
	{
		constexpr auto charcoal = rgb(0x1C1B1E);
		constexpr auto panel = rgb(0x262528);
		constexpr auto control = rgb(0x343236);
		constexpr auto hover = rgb(0x484145);
		constexpr auto caramel = rgb(0x594137);
		constexpr auto apricot = rgb(0xECA477);
		constexpr auto ivory = rgb(0xEFE9DF);
		constexpr auto stone = rgb(0xBDB6B0);

		style.FramePadding = { 6, 4 };
		style.ItemSpacing = { 8, 6 };
		style.FrameRounding = 4;
		style.GrabRounding = 4;
		style.PopupRounding = 5;
		style.TabRounding = 4;
		style.TabBarOverlineSize = 2;

		auto& c = style.Colors;
		c[ImGuiCol_Text] = ivory;
		c[ImGuiCol_TextDisabled] = stone;
		c[ImGuiCol_WindowBg] = panel;
		c[ImGuiCol_ChildBg] = rgb(0x262528, 0);
		c[ImGuiCol_PopupBg] = rgb(0x2D2B2F);
		c[ImGuiCol_Border] = rgb(0x423F43);
		c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgCollapsed] = charcoal;
		c[ImGuiCol_TitleBgActive] = panel;
		c[ImGuiCol_MenuBarBg] = charcoal;
		c[ImGuiCol_ScrollbarBg] = charcoal;
		c[ImGuiCol_ScrollbarGrab] = rgb(0x514D51);
		c[ImGuiCol_ScrollbarGrabHovered] = rgb(0x71676A);
		c[ImGuiCol_ScrollbarGrabActive] = rgb(0xA97B65);

		c[ImGuiCol_FrameBg] = charcoal;
		c[ImGuiCol_FrameBgHovered] = rgb(0x3E3635);
		c[ImGuiCol_FrameBgActive] = caramel;
		c[ImGuiCol_CheckboxSelectedBg] = rgb(0x334039);
		c[ImGuiCol_CheckMark] = EditorTheme::Success;
		c[ImGuiCol_SliderGrab] = rgb(0xCC8969);
		c[ImGuiCol_SliderGrabActive] = apricot;
		c[ImGuiCol_Button] = control;
		c[ImGuiCol_Header] = control;
		c[ImGuiCol_ButtonHovered] = c[ImGuiCol_HeaderHovered] = hover;
		c[ImGuiCol_ButtonActive] = c[ImGuiCol_HeaderActive] = rgb(0x74513F);
		c[ImGuiCol_Separator] = c[ImGuiCol_Border];
		c[ImGuiCol_SeparatorHovered] = rgb(0xBC8469);
		c[ImGuiCol_SeparatorActive] = apricot;
		c[ImGuiCol_ResizeGrip] = rgb(0xECA477, .22f);
		c[ImGuiCol_ResizeGripHovered] = rgb(0xECA477, .7f);
		c[ImGuiCol_ResizeGripActive] = apricot;
		c[ImGuiCol_InputTextCursor] = ivory;

		c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = charcoal;
		c[ImGuiCol_TabHovered] = hover;
		c[ImGuiCol_TabSelected] = control;
		c[ImGuiCol_TabDimmedSelected] = panel;
		c[ImGuiCol_TabSelectedOverline] = apricot;
		c[ImGuiCol_TabDimmedSelectedOverline] = rgb(0xECA477, .55f);
		c[ImGuiCol_DockingPreview] = rgb(0xECA477, .5f);
		c[ImGuiCol_DockingEmptyBg] = charcoal;
		c[ImGuiCol_PlotLines] = EditorTheme::Success;
		c[ImGuiCol_PlotHistogram] = apricot;
		c[ImGuiCol_PlotLinesHovered] = c[ImGuiCol_PlotHistogramHovered] = EditorTheme::Warning;
		c[ImGuiCol_TableHeaderBg] = control;
		c[ImGuiCol_TableBorderStrong] = c[ImGuiCol_Border];
		c[ImGuiCol_TableBorderLight] = control;
		c[ImGuiCol_TableRowBgAlt] = rgb(0xEFE9DF, .04f);
		c[ImGuiCol_TextLink] = apricot;
		c[ImGuiCol_TextSelectedBg] = rgb(0xECA477, .28f);
		c[ImGuiCol_TreeLines] = c[ImGuiCol_Border];
		c[ImGuiCol_DragDropTarget] = apricot;
		c[ImGuiCol_DragDropTargetBg] = rgb(0xECA477, .12f);
		c[ImGuiCol_UnsavedMarker] = EditorTheme::Warning;
		c[ImGuiCol_NavCursor] = c[ImGuiCol_NavWindowingHighlight] = apricot;
		c[ImGuiCol_NavWindowingDimBg] = rgb(0x100F12, .45f);
		c[ImGuiCol_ModalWindowDimBg] = rgb(0x100F12, .65f);
	}
}

COLORMODE EditorTheme::Load(pugi::xml_node editor)
{
	// A malformed value must not silently select Light mode (zero).
	const std::string_view value = editor.child("ColorMode").attribute("value").as_string();
	int id;
	const auto end = value.data() + value.size();
	const auto result = std::from_chars(value.data(), end, id);
	if (result.ec != std::errc{} || result.ptr != end || id < LightMode || id > LightsteamEmber)
		return Default;
	return static_cast<COLORMODE>(id);
}

void EditorTheme::Save(pugi::xml_node editor, COLORMODE mode)
{
	auto node = editor.child("ColorMode");
	if (!node) node = editor.append_child("ColorMode");
	if (!node.attribute("value")) node.append_attribute("value");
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
	case COLORMODE::LightMode: ImGui::StyleColorsLight(&style); break;
	case COLORMODE::DarkMode: ImGui::StyleColorsDark(&style); break;
	case COLORMODE::ClassicMode: ImGui::StyleColorsClassic(&style); break;
	case COLORMODE::LightsteamEmber:
		ImGui::StyleColorsDark(&style);
		ApplyEmber(style);
		break;
	}
}
