#include "ImGuiUtilities.h"

namespace ImGui
{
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

	void EmptyWindowOptions()
	{
		MenuItem("No options available", nullptr, false, false);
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
