#define IMGUI_DEFINE_MATH_OPERATORS
#include "EditorOverlays.h"
#include "EditorTheme.h"
#include "WindowAIChat.h"
#include "WindowConsole.h"

#include <cmath>

namespace
{
	using Tool = EditorOverlays::Tool;

	struct Sector
	{
		Tool tool;
		const char* label;
		ImVec2 direction;
		bool open;
		bool busy = false;
		bool waiting = false;
	};

	Tool Direction(ImVec2 offset, float radius, bool gesture)
	{
		const float distance = ImLengthSqr(offset);
		if (distance < radius * radius * .04f)
			return Tool::None;
		if (!gesture && distance > radius * radius)
			return Tool::None;
		if (std::abs(offset.x) > std::abs(offset.y))
		{
			return offset.x > 0 ? Tool::Ember : Tool::Inspector;
		}
		return offset.y > 0 ? Tool::Library : Tool::Find;
	}

	void DrawSector(const Sector& sector, bool hovered, ImVec2 center, float radius)
	{
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const float angle = std::atan2(sector.direction.y, sector.direction.x);
		const float sweep = IM_PI * .25f - .008f;
		const float size = ImMin(ImGui::GetFontSize(), radius * .11f);
		const ImU32 accent = ImGui::GetColorU32(ImGuiCol_TextLink);
		const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
		const ImGuiCol_ background = hovered ? ImGuiCol_HeaderHovered : ImGuiCol_PopupBg;
		draw->PathLineTo(center);
		draw->PathArcTo(center, radius, angle - sweep, angle + sweep);
		draw->PathFillConvex(ImGui::GetColorU32(background));
		if (hovered || sector.open)
		{
			draw->PathArcTo(center, radius - 2, angle - sweep, angle + sweep);
			draw->PathStroke(accent, hovered ? 3.f : 1.f);
		}

		const ImVec2 pos = center + sector.direction * (radius * .61f);
		const ImTextureID icon = ImGui::GetLabelIcon(sector.tool == Tool::Ember ? WindowAIChat::Title : sector.label);
		const ImVec2 iconMin = pos - ImVec2(.8f, 1.45f) * size;
		if (icon)
		{
			draw->AddImage(icon, iconMin, iconMin + ImVec2(1.6f, 1.6f) * size, {0, 0}, {1, 1}, sector.open ? accent : text);
		}
		const float width = ImGui::CalcTextSize(sector.label).x * (size / ImGui::GetFontSize());
		const ImVec2 label = pos + ImVec2(-width * .5f, icon ? size * .45f : -size * .5f);
		draw->AddText(ImGui::GetFont(), size, label, text, sector.label);
		if (sector.waiting || sector.busy)
		{
			const ImVec2 at = pos + ImVec2(1.15f, -1.12f) * size;
			const float pulse = .65f + .35f * std::sin(float(ImGui::GetTime()) * 5.f);
			const ImU32 color = sector.waiting ? ImGui::GetColorU32(EditorTheme::Warning) : ImGui::GetColorU32(ImGuiCol_TextLink, pulse);
			draw->AddCircleFilled(at, size * .28f, color);
		}
	}
}

bool EditorOverlays::RadialOpen() const
{
	return radialOpen;
}

EditorOverlays::Tool EditorOverlays::Radial(
	bool allowOpen, bool overScene, bool find, bool inspector, bool emberOpen, bool library, WindowAIChat& chat, bool importing)
{
	constexpr const char* popup = "##SceneRadial";
	const ImVec2 mouse = ImGui::GetMousePos();
	const ImGuiIO& io = ImGui::GetIO();
	const bool space = ImGui::IsKeyChordPressed(ImGuiKey_Space);
	const bool function = ImGui::IsKeyChordPressed(ImGuiKey_F1);
	const bool pressed = space || function;
	const bool opening = !ImGui::IsPopupOpen(popup);
	radialOpen = false;
	if (opening)
	{
		const ImGuiViewport* hovered = ImGui::GetCurrentContext()->MouseViewport;
		const bool typing = (io.WantTextInput || ImGui::IsAnyItemActive()) && !chat.YieldsSpace();
		const bool requested = function || (space && overScene && !typing);
		if (!allowOpen || !requested || io.AppFocusLost || ImGui::IsAnyMouseDown() || ImGui::GetDragDropPayload() ||
			ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || !hovered ||
			!ImRect(hovered->Pos, hovered->Pos + hovered->Size).Contains(mouse))
			return Tool::None;
		openedBy = function ? ImGuiKey_F1 : ImGuiKey_Space;
		openedIn = hovered->ID;
		holding = true;
		pressedAt = ImGui::GetTime();
		anchor = mouse;
		ImGui::OpenPopup(popup);
	}
	// An asset editor can have a platform window of its own.
	const ImGuiViewport* viewport = ImGui::FindViewportByID(openedIn);
	if (!viewport)
		viewport = ImGui::GetMainViewport();

	// Capture outside clicks without creating a movable tool or a separate platform window.
	radialOpen = true;
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowPos(viewport->Pos);
	ImGui::SetNextWindowSize(viewport->Size);
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav;
	if (!ImGui::BeginPopup(popup, flags))
		return Tool::None;

	const float edge = ImMin(viewport->Size.x, viewport->Size.y);
	const float radius = ImMin(ImGui::GetFontSize() * 9.5f, edge * .47f);
	const ImVec2 margin(radius + 2, radius + 2);
	const ImVec2 center = ImClamp(anchor, viewport->Pos + margin, viewport->Pos + viewport->Size - margin);
	const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	const Tool selected = holding && !click ? Direction(mouse - anchor, radius, true) : Direction(mouse - center, radius, false);
	const bool cancel = io.AppFocusLost || !ImGui::IsMousePosValid() || ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
		ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (!opening && pressed) || ImGui::IsKeyPressed(ImGuiKey_F5, false) ||
		ImGui::IsKeyPressed(ImGuiKey_F8, false);
	const bool released = holding && !ImGui::IsKeyDown(openedBy);
	if (released)
		holding = false;
	const bool tap = released && selected == Tool::None && ImGui::GetTime() - pressedAt < .24;
	if (cancel || click || (released && !tap))
	{
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return cancel ? Tool::None : selected;
	}

	const Sector sectors[] = {{Tool::Find, "Find", {0, -1}, find}, {Tool::Inspector, "Inspector", {-1, 0}, inspector},
		{Tool::Ember, "Ember", {1, 0}, emberOpen, chat.Working() != 0, chat.PendingRequest() != nullptr},
		{Tool::Library, "Library", {0, 1}, library, importing}};
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddCircleFilled(center + ImVec2(0, 2), radius + 2, IM_COL32(0, 0, 0, 85));
	for (const Sector& sector : sectors)
		DrawSector(sector, sector.tool == selected, center, radius);
	draw->AddCircleFilled(center, radius * .2f, ImGui::GetColorU32(ImGuiCol_TitleBg));
	draw->AddCircleFilled(center, radius * .035f, ImGui::GetColorU32(ImGuiCol_TextDisabled));
	ImGui::EndPopup();
	return Tool::None;
}

void EditorOverlays::Console(WindowConsole& console, const ImRect& room)
{
	const ImVec2 origin = room.Min + ImVec2(ImGui::GetFontSize(), ImGui::GetFontSize());
	console.DrawMessages(origin, room.GetWidth() * .55f);
}

int EditorOverlays::OverlayFlags() const
{
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav;
	if (radialOpen || ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::GetDragDropPayload())
		flags |= ImGuiWindowFlags_NoMouseInputs;
	return flags;
}

bool EditorOverlays::EmberNotice(WindowAIChat& chat, const ImRect& room)
{
	const Ember::Conversation* pending = chat.PendingRequest();
	if (!pending && (chat.noticeUntil <= ImGui::GetTime() || chat.notice.empty()))
		return false;
	if (room.GetWidth() < 1 || room.GetHeight() < 1)
		return false;
	std::string title = chat.notice;
	if (pending)
	{
		title = pending->worker ? pending->worker->name : "Ember";
		const bool question = pending->task && pending->task->state == Ember::Checklist::Waiting;
		title += question ? " needs your reply" : " needs approval";
	}

	const float em = ImGui::GetFontSize();
	const float width = ImMin(ImGui::CalcTextSize(title.c_str()).x + em * 3.8f, room.GetWidth() * .39f);
	const ImVec2 size(width, em * 2.45f);
	const ImVec2 pos(ImMax(room.Min.x, room.Max.x - width - em), room.Min.y + em);
	ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	bool clicked = false;
	if (ImGui::Begin("##EmberNotice", nullptr, OverlayFlags()))
	{
		clicked = ImGui::InvisibleButton("##ShowNotification", size);
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const bool hovered = ImGui::IsItemHovered();
		const ImU32 background = ImGui::GetColorU32(hovered ? ImGuiCol_HeaderHovered : ImGuiCol_PopupBg);
		draw->AddRectFilled(pos, pos + size, background, em * .5f);
		const ImU32 accent = ImGui::GetColorU32(pending ? EditorTheme::Warning : EditorTheme::Success);
		draw->AddCircleFilled(pos + ImVec2(em, size.y * .5f), em * .28f, accent);
		const ImVec2 label = pos + ImVec2(em * 1.8f, (size.y - em) * .5f);
		const float right = pos.x + width - em * .6f;
		if (right > label.x)
		{
			ImGui::RenderTextEllipsis(draw, label, {right, label.y + em}, right, title.data(), title.data() + title.size(), nullptr);
		}
		if (hovered)
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	}
	ImGui::End();
	ImGui::PopStyleVar();
	if (clicked)
		chat.OpenNotification();
	return clicked;
}
