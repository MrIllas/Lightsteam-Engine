#pragma once
// Add all new ImGui functionality here. Keep the third-party ImGui sources unchanged.
#include "ImGui/imgui.h"
#include "ImGui/imgui_internal.h"

#include <Windows.h>
#include <string>


namespace ImGui
{
	using LabelIconProvider = ImTextureID (*)(void*, const char*);

	inline void SetLabelIconProvider(void* data, LabelIconProvider provider)
	{
		ImGuiContext* context = GetCurrentContext();
		context->LabelIconData = data;
		context->LabelIcon = provider;
	}

	inline ImTextureID GetLabelIcon(const char* label)
	{
		return GetCurrentContext()->GetLabelIcon(label);
	}

	inline void EmptyWindowOptions()
	{
		MenuItem("No options available", nullptr, false, false);
	}

	template<class DrawOptions = void(*)()>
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
				tab->Offset = ImMax(0.0f, node->TabBar->BarRect.GetWidth() - tab->Width);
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
					GetWindowDrawList()->AddImage(icon, pos, {pos.x + size, pos.y + size}, {0,0}, {1,1}, GetColorU32(ImGuiCol_Text));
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

	inline void AddUnderLine(ImColor col_)
	{
		ImVec2 min = ImGui::GetItemRectMin();
		ImVec2 max = ImGui::GetItemRectMax();
		min.y = max.y;
		ImGui::GetWindowDrawList()->AddLine(min, max, col_, 1.0f);
	}

	inline void TextURL(const char* name_, const char* URL_, uint8_t SameLineBefore_ = 0, uint8_t SameLineAfter_ = 0)
	{
		if (1 == SameLineBefore_) { ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x); }
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextLink]);
		ImGui::Text(name_);
		ImGui::PopStyleColor();
		if (ImGui::IsItemHovered())
		{
			if (ImGui::IsMouseClicked(0))
			{
				ShellExecute(0, 0, URL_, 0, 0, SW_SHOW);
			}
			AddUnderLine(ImGui::GetStyle().Colors[ImGuiCol_TextLink]);
			ImGui::SetTooltip("  Open in browser\n%s", URL_);
		}
		else
		{
			AddUnderLine(ImGui::GetStyle().Colors[ImGuiCol_Button]);
		}
		if (1 == SameLineAfter_) { ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x); }
	}


	/*
		Method from the own ImGui creator
		https://github.com/ocornut/imgui/issues/319#issuecomment-147364392
	*/
	inline void DrawSplitter(int split_vertically, float thickness, float* size0, float* size1, float min_size0, float min_size1)
	{
		ImVec2 backup_pos = ImGui::GetCursorPos();
		if (split_vertically)
			ImGui::SetCursorPosY(backup_pos.y + *size0);
		else
			ImGui::SetCursorPosX(backup_pos.x + *size0);

		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0, 0, 0, 0));          // We don't draw while active/pressed because as we move the panes the splitter button will be 1 frame late
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.6f, 0.6f, 0.6f, 0.10f));
		ImGui::SetNextItemAllowOverlap();
		ImGui::Button("##Splitter", ImVec2(!split_vertically ? thickness : -1.0f, split_vertically ? thickness : -1.0f));
		ImGui::PopStyleColor(3);

		if (ImGui::IsItemActive())
		{
			float mouse_delta = split_vertically ? ImGui::GetIO().MouseDelta.y : ImGui::GetIO().MouseDelta.x;

			// Minimum pane size
			if (mouse_delta < min_size0 - *size0)
				mouse_delta = min_size0 - *size0;
			if (mouse_delta > *size1 - min_size1)
				mouse_delta = *size1 - min_size1;

			// Apply resize
			*size0 += mouse_delta;
			*size1 -= mouse_delta;
		}
		ImGui::SetCursorPos(backup_pos);
	}
}
