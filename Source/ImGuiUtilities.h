#pragma once
// Add all new ImGui functionality here. Keep the third-party ImGui sources unchanged.
#include "ImGui/imgui.h"
#include "ImGui/imgui_internal.h"

#include <Windows.h>
#include <string>
#include "RenderProfile.h"


namespace ImGui
{
	using LabelIconProvider = ImTextureID (*)(void*, const char*);

	void SetLabelIconProvider(void* data, LabelIconProvider provider);

	ImTextureID GetLabelIcon(const char* label);

	bool RenderProfileCombo(const char* label, RenderProfile& profile, bool allowInherit = false, bool mixed = false);

	ImU32 DrawToggleFrame(const ImRect& bounds, bool selected, bool hovered, bool held);
	bool ToggleButton(const char* label, bool selected, ImTextureID icon = ImTextureID_Invalid, float padding = 0.f);

	// Dock a window that has no saved layout next to the Scene or Game.
	void DockBesideScene(const char* name);
	bool IconButton(const char* label, const char* tooltip);
	float HierarchyIndent();
	void DrawHierarchyGuides(ImVec2 pos, int depth);
	void DrawHierarchyArrow(ImVec2 pos, ImU32 tint, bool open);

	void EmptyWindowOptions();

	template<class DrawOptions = void (*)()>
	inline bool BeginEditorWindow(const char* name, bool* open, ImGuiWindowFlags flags = 0,
		DrawOptions drawOptions = EmptyWindowOptions, ImVec2 padding = GetStyle().WindowPadding)
	{
		// Give floating windows the same tab controls and keep only the per-tab close buttons.
		ImGuiWindowClass windowClass;
		windowClass.DockingAlwaysTabBar = true;
		windowClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoCloseButton;
		SetNextWindowClass(&windowClass);
		// Begin captures the panel padding. Restore the theme before drawing its popup.
		PushStyleVar(ImGuiStyleVar_WindowPadding, padding);
		const bool visible = Begin(name, open, flags);
		PopStyleVar();
		if (!visible) return false;

		ImGuiDockNode* node = GetWindowDockNode();
		if (node && node->VisibleWindow == GetCurrentWindow() && DockNodeBeginAmendTabBar(node))
		{
			// Trailing tabs follow the last label by default. Pin this one to the right edge.
			constexpr const char* button = "##WindowOptions";
			if (auto* tab = TabBarFindTabByID(node->TabBar, GetID(button)))
			{
				tab->Offset = ImMax(0.0f, node->TabBar->BarRect.GetWidth() - tab->Width);
			}
			PushStyleColor(ImGuiCol_Tab, 0);
			PushStyleColor(ImGuiCol_TabDimmed, 0);
			SetNextItemWidth(GetFrameHeight());
			const bool clicked = TabItemButton(button, ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip);
			PopStyleColor(2);
			if (IsItemVisible())
			{
				const ImVec2 center = GetCurrentContext()->LastItemData.Rect.GetCenter();
				const float size = GetFontSize();
				const ImVec2 pos(center.x - size * 0.5f, center.y - size * 0.5f);
				if (ImTextureID icon = GetLabelIcon("Icon.More"))
				{
					GetWindowDrawList()->AddImage(icon, pos, {pos.x + size, pos.y + size}, {0, 0}, {1, 1}, GetColorU32(ImGuiCol_Text));
				}
			}
			DockNodeEndAmendTabBar();

			// Open in the active window's ID scope so each tab owns its menu.
			if (clicked) OpenPopup(button);
			if (BeginPopup(button))
			{
				drawOptions();
				EndPopup();
			}
		}
		return true;
	}

	void AddUnderLine(ImColor col);

	void TextURL(const char* name, const char* url, uint8_t sameLineBefore = 0, uint8_t sameLineAfter = 0);


	/*
		Method from the own ImGui creator
		https://github.com/ocornut/imgui/issues/319#issuecomment-147364392
	*/
	void DrawSplitter(int splitVertically, float thickness, float* size0, float* size1, float minSize0, float minSize1);
}
