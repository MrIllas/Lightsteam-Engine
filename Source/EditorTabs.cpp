#define IMGUI_DEFINE_MATH_OPERATORS
#include "EditorTabs.h"
#include "AssetEditor.h"
#include "EditorDrawer.h"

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

AssetEditor* EditorTabs::Front() const
{
	return front && front->enabled && front->Docked() ? front : nullptr;
}

void EditorTabs::Show(AssetEditor* editor)
{
	front = editor;
	select = true;
}

AssetEditor* EditorTabs::Focused() const
{
	const ImGuiWindow* focused = ImGui::GetCurrentContext()->NavWindow;
	if (!focused) return Front();
	for (AssetEditor* editor : editors)
	{
		if (editor->enabled && editor->Owns(focused)) return editor;
	}
	return nullptr;
}

bool EditorTabs::TookFocus() const
{
	return ImGui::TookFocus(stripName);
}

void EditorTabs::Draw(const char* view, bool playing)
{
	if (front && !Front()) Show(nullptr);
	// Only the view has a tab during Play. Select the tab of the editor again on Stop.
	if (playing) select = true;

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 4));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
	const bool visible = ImGui::BeginViewportSideBar(stripName, ImGui::GetMainViewport(), ImGuiDir_Up, StripHeight(), stripFlags);
	ImGui::PopStyleColor();
	ImGui::PopStyleVar(2);
	if (visible && ImGui::BeginTabBar("##Tabs", ImGuiTabBarFlags_FittingPolicyScroll))
	{
		const bool selecting = std::exchange(select, playing);
		AssetEditor* const shown = playing ? nullptr : front;
		for (size_t i = 0; i <= editors.size(); ++i)
		{
			AssetEditor* editor = i ? editors[i - 1] : nullptr;
			if (editor && (playing || !editor->enabled || !editor->Docked())) continue;
			// ImGui switches the tab on the next frame. Until then, its selection is the old one.
			const ImGuiTabItemFlags flags = selecting && editor == shown ? ImGuiTabItemFlags_SetSelected : 0;
			ImGui::PushID(int(i));
			bool open = true;
			const std::string label = editor ? editor->AssetName() + "###Tab" : std::string(view) + "###Tab";
			const ImGuiTabItemFlags unsaved = editor && editor->Unsaved() ? ImGuiTabItemFlags_UnsavedDocument : 0;
			if (ImGui::BeginTabItem(label.c_str(), editor ? &open : nullptr, flags | unsaved))
			{
				if (!selecting) front = editor;
				ImGui::EndTabItem();
			}
			if (editor) DrawTab(editor);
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

void EditorTabs::DrawTab(AssetEditor* editor)
{
	const ImVec2 corner = ImGui::GetItemRectMin();
	if (ImGui::BeginPopupContextItem("##TabOptions"))
	{
		if (ImGui::MenuItem("Move to Own Window")) editor->Float(corner + ImVec2(32, 2 * StripHeight()), false);
		if (ImGui::MenuItem("Close")) editor->Close();
		ImGui::EndPopup();
	}
	if (!ImGui::IsItemActive() || !ImGui::IsMouseDragging(ImGuiMouseButton_Left)) return;
	const ImVec2 mouse = ImGui::GetMousePos();
	const float height = StripHeight();
	if (mouse.y > corner.y - height && mouse.y < corner.y + 2 * height) return;
	editor->Float(mouse - ImVec2(90, EditorDrawer::HeaderHeight() * .5f), true);
}

void EditorTabs::DropTarget()
{
	if (AssetEditor* editor = std::exchange(dropped, nullptr); editor && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
	{
		editor->Dock();
		Show(editor);
		return;
	}
	const std::vector<AssetEditor*>::const_iterator moving = std::ranges::find_if(editors, &AssetEditor::Dragged);
	if (moving == editors.end()) return;

	ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float height = StripHeight();
	const float top = viewport->WorkPos.y - height;
	const ImRect strip(viewport->Pos.x, top, viewport->Pos.x + viewport->Size.x, top + height);
	if (!strip.Contains(ImGui::GetMousePos())) return;
	dropped = *moving;
	ImDrawList* draw = ImGui::GetForegroundDrawList(viewport);
	draw->AddRectFilled(strip.Min, strip.Max, ImGui::GetColorU32(ImGuiCol_MenuBarBg));
	draw->AddRectFilled(strip.Min, strip.Max, ImGui::GetColorU32(ImGuiCol_DockingPreview, .5f));
	const char* hint = "Drop to open as a tab";
	draw->AddText(strip.GetCenter() - ImGui::CalcTextSize(hint) * .5f, ImGui::GetColorU32(ImGuiCol_Text), hint);
}
