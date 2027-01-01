#define IMGUI_DEFINE_MATH_OPERATORS
#include "EditorTabs.h"
#include "PanelEditor.h"
#include "EditorTitleBar.h"

#include <algorithm>
#include <utility>

namespace
{
	constexpr const char* stripName = "##EditorTabs";
	constexpr ImGuiWindowFlags stripFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus |
		ImGuiWindowFlags_NoNav;

	float StripHeight()
	{
		return ImGui::GetFrameHeight() + 4;
	}
}

PanelEditor* EditorTabs::Front() const
{
	return front && front->enabled && front->Docked() ? front : nullptr;
}

void EditorTabs::Show(PanelEditor* editor)
{
	front = editor;
	select = true;
}

void EditorTabs::UpdateFocus(bool playing)
{
	const ImGuiWindow* window = ImGui::GetCurrentContext()->NavWindow;
	if (playing || !window)
	{
		focused = playing ? nullptr : Front();
		return;
	}
	const ImGuiWindow* root = window->RootWindow;
	if ((root->Flags & ImGuiWindowFlags_Popup) || root->ID == ImHashStr("##MainMenuBar"))
		return;

	focused = nullptr;
	for (PanelEditor* editor : editors)
	{
		if (editor->enabled && editor->Owns(window))
		{
			focused = editor;
			break;
		}
	}
}

PanelEditor* EditorTabs::Focused() const
{
	if (!focused || !focused->enabled)
		return nullptr;
	if (focused->Docked() && focused != Front())
		return nullptr;
	return focused;
}

bool EditorTabs::TookFocus() const
{
	return ImGui::TookFocus(stripName);
}

void EditorTabs::Draw(const char* view, bool playing)
{
	if (front && !Front())
		Show(nullptr);
	// Only the view has a tab during Play. Select the tab of the editor again on Stop.
	if (playing)
		select = true;

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 4));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
	const bool visible = ImGui::BeginViewportSideBar(stripName, ImGui::GetMainViewport(), ImGuiDir_Up, StripHeight(), stripFlags);
	ImGui::PopStyleColor();
	ImGui::PopStyleVar(2);
	if (visible && ImGui::BeginTabBar("##Tabs", ImGuiTabBarFlags_FittingPolicyScroll))
	{
		const bool selecting = std::exchange(select, playing);
		PanelEditor* const shown = playing ? nullptr : front;
		for (size_t i = 0; i <= editors.size(); ++i)
		{
			PanelEditor* editor = i ? editors[i - 1] : nullptr;
			if (editor && (playing || !editor->enabled || !editor->Docked()))
				continue;
			// ImGui switches the tab on the next frame. Until then, its selection is the old one.
			const ImGuiTabItemFlags flags = selecting && editor == shown ? ImGuiTabItemFlags_SetSelected : 0;
			ImGui::PushID(int(i));
			bool open = true;
			const std::string label = editor ? editor->TabName() + "###Tab" : std::string(view) + "###Tab";
			const ImGuiTabItemFlags unsaved = editor && editor->Unsaved() ? ImGuiTabItemFlags_UnsavedDocument : 0;
			if (ImGui::BeginTabItem(label.c_str(), editor ? &open : nullptr, flags | unsaved))
			{
				if (!selecting)
					front = editor;
				ImGui::EndTabItem();
			}
			if (editor)
				DrawTab(editor);
			ImGui::PopID();
			if (!open)
			{
				editor->Close();
				// The question about unsaved changes can keep the tab open.
				select = true;
			}
		}
		ImGui::EndTabBar();
	}
	ImGui::End();
}

void EditorTabs::DrawTab(PanelEditor* editor)
{
	const ImVec2 corner = ImGui::GetItemRectMin();
	if (ImGui::BeginPopupContextItem("##TabOptions"))
	{
		if (ImGui::MenuItem("Move to Own Window"))
			editor->Float(corner + ImVec2(32, 2 * StripHeight()), false);
		if (ImGui::MenuItem("Close"))
			editor->Close();
		ImGui::EndPopup();
	}
	if (!ImGui::IsItemActive() || !ImGui::IsMouseDragging(ImGuiMouseButton_Left))
		return;
	const ImVec2 mouse = ImGui::GetMousePos();
	const float height = StripHeight();
	if (mouse.y > corner.y - height && mouse.y < corner.y + 2 * height)
		return;
	editor->Float(mouse - ImVec2(90, EditorTitleBar::Height() * .5f), true);
}

void EditorTabs::DropTarget()
{
	if (PanelEditor* editor = std::exchange(dropped, nullptr); editor && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		editor->Dock();
		return;
	}
	ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float height = StripHeight();
	const float top = viewport->WorkPos.y - height;
	const ImRect strip(viewport->Pos.x, top, viewport->Pos.x + viewport->Size.x, top + height);
	for (PanelEditor* editor : editors)
	{
		if (editor->DroppedOn(strip))
		{
			editor->Dock();
			return;
		}
	}

	const std::vector<PanelEditor*>::const_iterator moving = std::ranges::find_if(editors, &PanelEditor::Dragged);
	if (moving == editors.end())
		return;

	if (!strip.Contains(ImGui::GetMousePos()))
		return;
	dropped = *moving;
	ImDrawList* draw = ImGui::GetForegroundDrawList(viewport);
	draw->AddRectFilled(strip.Min, strip.Max, ImGui::GetColorU32(ImGuiCol_MenuBarBg));
	draw->AddRectFilled(strip.Min, strip.Max, ImGui::GetColorU32(ImGuiCol_DockingPreview, .5f));
	const char* hint = "Drop to open as a tab";
	draw->AddText(strip.GetCenter() - ImGui::CalcTextSize(hint) * .5f, ImGui::GetColorU32(ImGuiCol_Text), hint);
}

void EditorTabs::Add(PanelEditor& editor)
{
	editors.push_back(&editor);
}

const std::vector<PanelEditor*>& EditorTabs::Editors() const
{
	return editors;
}
