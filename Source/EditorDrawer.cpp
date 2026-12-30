#include "EditorDrawer.h"

#include <cmath>

float EditorDrawer::HeaderHeight()
{
	return ImMax(35.f, ImGui::GetFrameHeight() + 10.f);
}

bool EditorDrawer::Begin(const Window& tool)
{
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse;
	if (tool.keepFocus) flags |= ImGuiWindowFlags_NoFocusOnAppearing;
	if (!tool.enabled) flags |= ImGuiWindowFlags_NoInputs;
	ImGui::SetNextWindowDockID(0);
	const bool visible = ImGui::Begin(tool.name.c_str(), nullptr, flags);
	if (visible && tool.keepFocus) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
	return visible;
}

ImRect EditorDrawer::DrawHeader(const char* icon)
{
	const ImVec2 pos = ImGui::GetWindowPos();
	const float width = ImGui::GetWindowWidth();
	const float height = HeaderHeight();
	const float padding = ImGui::GetStyle().WindowPadding.x;
	const float font = ImGui::GetFontSize();
	const float top = pos.y + (height + 4.f - font) * .5f;
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(pos, {pos.x + width, pos.y + height}, ImGui::GetColorU32(ImGuiCol_TitleBgActive));

	ImRect room(pos.x + padding, top, pos.x + width - padding, top + font);
	if (const ImTextureID texture = ImGui::GetLabelIcon(icon))
	{
		draw->AddImage(texture, room.Min, {room.Min.x + font, room.Max.y}, {0, 0}, {1, 1}, ImGui::GetColorU32(ImGuiCol_Text));
		room.Min.x += font + padding;
	}
	return room;
}

bool EditorDrawer::OptionsButton(ImRect& room, const char* tooltip)
{
	const ImGuiStyle& style = ImGui::GetStyle();
	const float size = ImGui::GetFrameHeight();
	ImGui::SetCursorScreenPos({room.Max.x - size, room.GetCenter().y - size * .5f});
	room.Max.x -= size + style.WindowPadding.x;

	// Match the options button that other windows draw in their tab bar.
	const ImVec4 hover = ImGui::GetStyleColorVec4(ImGuiCol_TabHovered);
	ImGui::PushStyleColor(ImGuiCol_Button, 0);
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, hover);
	ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, style.FramePadding.y);
	const bool clicked = ImGui::IconButton("Icon.More", tooltip);
	ImGui::PopStyleVar();
	ImGui::PopStyleColor(3);
	return clicked;
}

bool EditorDrawer::DragEdge(ImGuiDir edge)
{
	const bool top = edge == ImGuiDir_Up;
	const ImVec2 pos = ImGui::GetWindowPos();
	const ImVec2 size = ImGui::GetWindowSize();
	ImGui::SetCursorScreenPos(pos);
	ImGui::InvisibleButton("##DrawerEdge", top ? ImVec2(size.x, Grip) : ImVec2(Grip, size.y));
	const bool dragging = ImGui::IsItemActive();
	if (dragging || ImGui::IsItemHovered())
	{
		const ImVec2 end = top ? ImVec2(pos.x + size.x, pos.y + 3) : ImVec2(pos.x + 3, pos.y + size.y);
		ImGui::SetMouseCursor(top ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
		ImGui::GetWindowDrawList()->AddRectFilled(pos, end, ImGui::GetColorU32(ImGuiCol_SeparatorActive));
	}
	return dragging;
}

void EditorDrawer::Slide(float target)
{
	opening = this->target == 0 && target > 0;
	if (this->target != target)
	{
		start = visible;
		this->target = target;
		progress = 0;
	}
	progress = ImMin(1.f, progress + ImGui::GetIO().DeltaTime / .18f);
	visible = std::lerp(start, target, progress * progress * (3.f - 2.f * progress));
}

void EditorDrawer::Reset()
{
	*this = {};
}
