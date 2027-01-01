#include "ImGuiUtilities.h"

#include "misc/cpp/imgui_stdlib.h"

namespace ImGui
{
	bool GraphicsPipelineCombo(const char* label, GraphicsPipeline& pipeline)
	{
		bool changed = false;
		if (BeginCombo(label, GraphicsPipelineName(pipeline)))
		{
			for (GraphicsPipeline option : {GraphicsPipeline::Rasterized, GraphicsPipeline::RayTracing, GraphicsPipeline::Polyx})
			{
				if (Selectable(GraphicsPipelineName(option), option == pipeline) && option != pipeline)
				{
					pipeline = option;
					changed = true;
				}
			}
			EndCombo();
		}
		return changed;
	}

	void SetLabelIconProvider(void* data, LabelIconProvider provider)
	{
		ImGuiContext* context = GetCurrentContext();
		context->LabelIconData = data;
		context->LabelIcon = provider;
	}

	ImTextureID GetLabelIcon(const char* label)
	{
		return GetCurrentContext()->GetLabelIcon(label);
	}

	ImU32 DrawToggleFrame(const ImRect& bounds, bool selected, bool hovered, bool held)
	{
		const ImGuiStyle& style = GetStyle();
		const ImVec4& text = style.Colors[ImGuiCol_Text];
		ImVec4 fill = style.Colors[ImGuiCol_WindowBg];
		fill.w = 1.f;
		if (selected)
		{
			const ImVec4& background = style.Colors[ImGuiCol_CheckboxSelectedBg];
			fill = ImLerp(fill, background, background.w);
		}
		else
		{
			fill = ImLerp(fill, ImVec4(0, 0, 0, 1), .14f);
		}
		if (hovered)
		{
			fill = ImLerp(fill, text, held ? .16f : .09f);
		}
		fill.w = 1.f;

		ImDrawList* draw = GetWindowDrawList();
		draw->AddRectFilled(bounds.Min, bounds.Max, GetColorU32(fill), style.FrameRounding);
		if (selected)
		{
			draw->AddRect(bounds.Min, bounds.Max, GetColorU32(ImGuiCol_CheckMark), style.FrameRounding);
			return GetColorU32(ImGuiCol_Text);
		}
		return GetColorU32(ImGuiCol_Text, hovered ? .68f : .52f);
	}

	bool ToggleButton(const char* label, bool selected, ImTextureID icon, float padding)
	{
		const float height = GetFrameHeight();
		ImVec2 size(height, height);
		if (icon == ImTextureID_Invalid)
		{
			size.x = CalcTextSize(label, nullptr, true).x + 2 * GetStyle().FramePadding.x;
		}
		const bool pressed = InvisibleButton(label, size, ImGuiButtonFlags_EnableNav);
		if (!IsItemVisible()) return pressed;

		ImRect bounds(GetItemRectMin(), GetItemRectMax());
		const ImU32 tint = DrawToggleFrame(bounds, selected, IsItemHovered(), IsItemActive());
		if (icon != ImTextureID_Invalid)
		{
			bounds.Expand(-padding);
			GetWindowDrawList()->AddImage(icon, bounds.Min, bounds.Max, {0, 0}, {1, 1}, tint);
		}
		else
		{
			const ImVec2& offset = GetStyle().FramePadding;
			const ImVec2 start(bounds.Min.x + offset.x, bounds.Min.y + offset.y);
			GetWindowDrawList()->AddText(start, tint, label, FindRenderedTextEnd(label));
		}
		return pressed;
	}

	bool IconButton(const char* label, const char* tooltip)
	{
		float size = ImGui::GetFrameHeight() - 2 * ImGui::GetStyle().FramePadding.y;
		ImVec4 tint = ImGui::GetStyleColorVec4(ImGuiCol_Text);
		bool clicked = ImGui::ImageButton(label, ImGui::GetLabelIcon(label), {size, size}, {0, 0}, {1, 1}, {}, tint);
		if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tooltip);
		return clicked;
	}

	bool SearchField(const char* label, std::string* text, ImGuiInputTextFlags flags)
	{
		const ImVec2 padding = GetStyle().FramePadding;
		const float size = GetFontSize();
		const ImVec2 cursor = GetCursorScreenPos();
		const ImVec2 start(cursor.x + 4, cursor.y + padding.y);
		PushStyleVar(ImGuiStyleVar_FramePadding, {padding.x + size + 4, padding.y});
		const bool changed = InputText(label, text, flags);
		PopStyleVar();
		if (const ImTextureID icon = GetLabelIcon("Hierarchy.search"))
		{
			GetWindowDrawList()->AddImage(icon, start, {start.x + size, start.y + size}, {0, 0}, {1, 1},
				GetColorU32(ImGuiCol_TextDisabled));
		}
		return changed;
	}

	float HierarchyIndent()
	{
		return GetFrameHeight() * .74f;
	}

	void DrawHierarchyGuides(ImVec2 pos, int depth)
	{
		const float height = GetFrameHeight();
		const float indent = HierarchyIndent();
		ImDrawList* draw = GetWindowDrawList();
		for (int level = 1; level < depth; ++level)
		{
			float guide = pos.x + (level + .5f) * indent;
			draw->AddLine({guide, pos.y}, {guide, pos.y + height}, GetColorU32(ImGuiCol_TextDisabled, .22f));
		}
	}

	void DrawHierarchyArrow(ImVec2 pos, ImU32 tint, bool open)
	{
		RenderArrow(GetWindowDrawList(), {pos.x + 3, pos.y + 4}, tint, open ? ImGuiDir_Down : ImGuiDir_Right, .8f);
	}

	bool TookFocus(const char* window)
	{
		const ImGuiContext& context = *GetCurrentContext();
		const ImGuiWindow* focused = context.NavWindow;
		return focused && focused->RootWindow->ID == ImHashStr(window) && context.OpenPopupStack.empty() && !IsAnyMouseDown();
	}

	const ImGuiWindow* WindowAt(ImVec2 point, const ImGuiViewport* viewport)
	{
		const ImVector<ImGuiWindow*>& windows = GetCurrentContext()->Windows;
		for (int i = windows.Size - 1; i >= 0; --i)
		{
			const ImGuiWindow* window = windows[i];
			if (viewport && window->Viewport != viewport) continue;
			if (!window->Active || window->Hidden || (window->Flags & ImGuiWindowFlags_NoMouseInputs)) continue;
			if (!window->OuterRectClipped.Contains(point)) continue;
			// A dock space can pass input through its empty central node.
			const float x = window->Pos.x + window->HitTestHoleOffset.x;
			const float y = window->Pos.y + window->HitTestHoleOffset.y;
			const ImRect hole(x, y, x + window->HitTestHoleSize.x, y + window->HitTestHoleSize.y);
			if (!hole.Contains(point)) return window;
		}
		return nullptr;
	}

	ImGuiTabBar* BeginWindowTabBar()
	{
		ImGuiDockNode* node = GetWindowDockNode();
		if (!node || node->VisibleWindow != GetCurrentWindow() || !DockNodeBeginAmendTabBar(node)) return nullptr;
		return node->TabBar;
	}

	bool WindowTabButton(const char* id, const char* icon, const char* fallback, float right)
	{
		// ImGui places trailing tabs after the last label. Anchor them to the window edge instead.
		ImGuiTabBar* bar = GetCurrentContext()->CurrentTabBar;
		if (ImGuiTabItem* tab = TabBarFindTabByID(bar, GetID(id)))
		{
			tab->Offset = ImMax(0.f, right - tab->Width);
		}
		PushStyleColor(ImGuiCol_Tab, 0);
		PushStyleColor(ImGuiCol_TabDimmed, 0);
		const ImTextureID texture = GetLabelIcon(icon);
		const float width = texture ? GetFrameHeight() : CalcTextSize(fallback).x + GetStyle().FramePadding.x * 2.f;
		SetNextItemWidth(width);
		const bool clicked = TabItemButton(id, ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoTooltip);
		PopStyleColor(2);
		if (IsItemVisible())
		{
			const ImVec2 center = GetCurrentContext()->LastItemData.Rect.GetCenter();
			const float size = ImMin(GetFontSize(), GetItemRectSize().x);
			const ImU32 tint = GetColorU32(ImGuiCol_Text);
			if (texture)
			{
				const ImVec2 pos(center.x - size * .5f, center.y - size * .5f);
				GetWindowDrawList()->AddImage(texture, pos, {pos.x + size, pos.y + size}, {0, 0}, {1, 1}, tint);
			}
			else
			{
				RenderTextClipped(GetItemRectMin(), GetItemRectMax(), fallback, nullptr, nullptr, {.5f, .5f});
			}
		}
		return clicked;
	}

	void AddUnderLine(ImColor col)
	{
		ImVec2 min = ImGui::GetItemRectMin();
		ImVec2 max = ImGui::GetItemRectMax();
		min.y = max.y;
		ImGui::GetWindowDrawList()->AddLine(min, max, col, 1.0f);
	}

	void TextURL(const char* name, const char* url, uint8_t sameLineBefore, uint8_t sameLineAfter)
	{
		if (1 == sameLineBefore)
		{
			ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
		}
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextLink]);
		ImGui::Text(name);
		ImGui::PopStyleColor();
		if (ImGui::IsItemHovered())
		{
			if (ImGui::IsMouseClicked(0))
			{
				ShellExecute(0, 0, url, 0, 0, SW_SHOW);
			}
			AddUnderLine(ImGui::GetStyle().Colors[ImGuiCol_TextLink]);
			ImGui::SetTooltip("  Open in browser\n%s", url);
		}
		else
		{
			AddUnderLine(ImGui::GetStyle().Colors[ImGuiCol_Button]);
		}
		if (1 == sameLineAfter)
		{
			ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
		}
	}

	void DrawSplitter(int splitVertically, float thickness, float* size0, float* size1, float minSize0, float minSize1)
	{
		ImVec2 backupPos = ImGui::GetCursorPos();
		if (splitVertically)
		{
			ImGui::SetCursorPosY(backupPos.y + *size0);
		}
		else
		{
			ImGui::SetCursorPosX(backupPos.x + *size0);
		}

		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0, 0, 0, 0)); // We don't draw while active/pressed because as we move the panes the splitter button will be 1 frame late
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.6f, 0.6f, 0.6f, 0.10f));
		ImGui::SetNextItemAllowOverlap();
		ImGui::Button("##Splitter", ImVec2(!splitVertically ? thickness : -1.0f, splitVertically ? thickness : -1.0f));
		ImGui::PopStyleColor(3);

		if (ImGui::IsItemActive())
		{
			float mouseDelta = splitVertically ? ImGui::GetIO().MouseDelta.y : ImGui::GetIO().MouseDelta.x;

			// Minimum pane size
			if (mouseDelta < minSize0 - *size0)
			{
				mouseDelta = minSize0 - *size0;
			}
			if (mouseDelta > *size1 - minSize1)
			{
				mouseDelta = *size1 - minSize1;
			}

			// Apply resize
			*size0 += mouseDelta;
			*size1 -= mouseDelta;
		}
		ImGui::SetCursorPos(backupPos);
	}
}
