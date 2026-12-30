#define IMGUI_DEFINE_MATH_OPERATORS
#include "EditorOverlays.h"
#include "EditorTheme.h"
#include "SceneToolbar.h"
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
		if (distance < radius * radius * .04f) return Tool::None;
		if (!gesture && distance > radius * radius) return Tool::None;
		if (std::abs(offset.x) > std::abs(offset.y))
		{
			return offset.x > 0 ? Tool::Ember : Tool::Inspector;
		}
		return offset.y > 0 ? Tool::Library : Tool::Find;
	}

	void DrawSector(const Sector& sector, bool hovered, ImVec2 center, float radius)
	{
		auto* draw = ImGui::GetWindowDrawList();
		const float angle = std::atan2(sector.direction.y, sector.direction.x);
		const float sweep = IM_PI * .25f - .008f;
		const float size = ImMin(ImGui::GetFontSize(), radius * .11f);
		const auto accent = ImGui::GetColorU32(ImGuiCol_TextLink);
		const auto text = ImGui::GetColorU32(ImGuiCol_Text);
		const auto background = hovered ? ImGuiCol_HeaderHovered : ImGuiCol_PopupBg;
		draw->PathLineTo(center);
		draw->PathArcTo(center, radius, angle - sweep, angle + sweep);
		draw->PathFillConvex(ImGui::GetColorU32(background));
		if (hovered || sector.open)
		{
			draw->PathArcTo(center, radius - 2, angle - sweep, angle + sweep);
			draw->PathStroke(accent, hovered ? 3.f : 1.f);
		}

		const auto pos = center + sector.direction * (radius * .61f);
		const auto icon = ImGui::GetLabelIcon(sector.tool == Tool::Ember ? WindowAIChat::Title : sector.label);
		const auto iconMin = pos - ImVec2(.8f, 1.45f) * size;
		if (icon)
		{
			draw->AddImage(icon, iconMin, iconMin + ImVec2(1.6f, 1.6f) * size, {0, 0}, {1, 1}, sector.open ? accent : text);
		}
		const float width = ImGui::CalcTextSize(sector.label).x * (size / ImGui::GetFontSize());
		const auto label = pos + ImVec2(-width * .5f, icon ? size * .45f : -size * .5f);
		draw->AddText(ImGui::GetFont(), size, label, text, sector.label);
		if (sector.waiting || sector.busy)
		{
			const auto at = pos + ImVec2(1.15f, -1.12f) * size;
			const float pulse = .65f + .35f * std::sin(float(ImGui::GetTime()) * 5.f);
			const auto color = sector.waiting ? ImGui::GetColorU32(EditorTheme::Warning) : ImGui::GetColorU32(ImGuiCol_TextLink, pulse);
			draw->AddCircleFilled(at, size * .28f, color);
		}
	}
}

bool EditorOverlays::RadialOpen() const
{
	return radialOpen;
}

EditorOverlays::Tool EditorOverlays::Radial(bool allowOpen, bool find, bool inspector, bool emberOpen,
	bool library, WindowAIChat& chat, bool importing)
{
	constexpr auto popup = "##SceneRadial";
	const auto* viewport = ImGui::GetMainViewport();
	const auto mouse = ImGui::GetMousePos();
	const auto& io = ImGui::GetIO();
	const bool pressed = ImGui::IsKeyChordPressed(ImGuiKey_Space);
	const bool opening = !ImGui::IsPopupOpen(popup);
	radialOpen = false;
	if (opening)
	{
		const bool typing = (io.WantTextInput || ImGui::IsAnyItemActive()) && !chat.YieldsSpace();
		if (!allowOpen || !pressed || typing || io.AppFocusLost ||
			ImGui::IsAnyMouseDown() || ImGui::GetDragDropPayload() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) ||
			!ImRect(viewport->Pos, viewport->Pos + viewport->Size).Contains(mouse)) return Tool::None;
		holding = true;
		pressedAt = ImGui::GetTime();
		anchor = mouse;
		ImGui::OpenPopup(popup);
	}

	// Capture outside clicks without creating a movable tool or a separate platform window.
	radialOpen = true;
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowPos(viewport->Pos);
	ImGui::SetNextWindowSize(viewport->Size);
	const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav;
	if (!ImGui::BeginPopup(popup, flags)) return Tool::None;

	const auto edge = ImMin(viewport->Size.x, viewport->Size.y);
	const float radius = ImMin(ImGui::GetFontSize() * 9.5f, edge * .47f);
	const ImVec2 margin(radius + 2, radius + 2);
	const auto center = ImClamp(anchor, viewport->Pos + margin, viewport->Pos + viewport->Size - margin);
	const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	const auto selected = holding && !click ? Direction(mouse - anchor, radius, true) : Direction(mouse - center, radius, false);
	const bool cancel = io.AppFocusLost || !ImGui::IsMousePosValid() || ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
		ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (!opening && pressed) || ImGui::IsKeyPressed(ImGuiKey_F1, false) ||
		ImGui::IsKeyPressed(ImGuiKey_F5, false) || ImGui::IsKeyPressed(ImGuiKey_F8, false);
	const bool released = holding && !ImGui::IsKeyDown(ImGuiKey_Space);
	if (released) holding = false;
	const bool tap = released && selected == Tool::None && ImGui::GetTime() - pressedAt < .24;
	if (cancel || click || (released && !tap))
	{
		ImGui::CloseCurrentPopup();
		ImGui::EndPopup();
		return cancel ? Tool::None : selected;
	}

	const Sector sectors[] =
	{
		{Tool::Find, "Find", {0, -1}, find},
		{Tool::Inspector, "Inspector", {-1, 0}, inspector},
		{Tool::Ember, "Ember", {1, 0}, emberOpen, chat.Working() != 0, chat.PendingRequest() != nullptr},
		{Tool::Library, "Library", {0, 1}, library, importing}
	};
	auto* draw = ImGui::GetWindowDrawList();
	draw->AddCircleFilled(center + ImVec2(0, 2), radius + 2, IM_COL32(0, 0, 0, 85));
	for (const auto& sector : sectors) DrawSector(sector, sector.tool == selected, center, radius);
	draw->AddCircleFilled(center, radius * .2f, ImGui::GetColorU32(ImGuiCol_TitleBg));
	draw->AddCircleFilled(center, radius * .035f, ImGui::GetColorU32(ImGuiCol_TextDisabled));
	ImGui::EndPopup();
	return Tool::None;
}

void EditorOverlays::Console(WindowConsole& console, float topInset, float rightInset)
{
	const auto* viewport = ImGui::GetMainViewport();
	const ImVec2 origin = viewport->Pos + ImVec2(ImGui::GetFontSize(), topInset + ImGui::GetFontSize());
	console.DrawMessages(origin, (viewport->Size.x - rightInset) * .55f);
}

int EditorOverlays::OverlayFlags() const
{
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav;
	if (radialOpen || ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
		ImGui::GetDragDropPayload()) flags |= ImGuiWindowFlags_NoMouseInputs;
	return flags;
}

bool EditorOverlays::EmberWork(WindowAIChat& chat, float width, float rightInset)
{
	ImGuiViewportP* viewport = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport());
	if (width <= 0 || viewport->Size.x < 1 || viewport->Size.y < 1) return false;
	const ImRect room = viewport->GetBuildWorkRect();
	const ImRect area = SceneToolbar::Slot({room.Max.x - rightInset, room.Min.y}, width);
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowPos(area.Min);
	ImGui::SetNextWindowSize(area.GetSize());
	ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	const bool visible = ImGui::Begin("##EmberWork", nullptr, OverlayFlags());
	ImGui::PopStyleVar(2);
	bool opened = false;
	if (visible)
	{
		SceneToolbar::DrawPill(area);
		opened = chat.Toolbar();
	}
	ImGui::End();
	return opened;
}

bool EditorOverlays::EmberNotice(WindowAIChat& chat, float topInset, float rightInset)
{
	const auto* pending = chat.PendingRequest();
	if (!pending && (chat.noticeUntil <= ImGui::GetTime() || chat.notice.empty())) return false;
	const auto* viewport = ImGui::GetMainViewport();
	if (viewport->Size.x < 1 || viewport->Size.y < 1) return false;
	std::string title = chat.notice;
	if (pending)
	{
		title = pending->worker ? pending->worker->name : "Ember";
		const bool question = pending->task && pending->task->state == Ember::Checklist::Waiting;
		title += question ? " needs your reply" : " needs approval";
	}

	const float em = ImGui::GetFontSize();
	const float width = ImMin(ImGui::CalcTextSize(title.c_str()).x + em * 3.8f, viewport->Size.x * .39f);
	const ImVec2 size(width, em * 2.45f);
	const auto pos = viewport->Pos + ImVec2(ImMax(0.f, viewport->Size.x - width - em - rightInset), topInset + em);
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	bool clicked = false;
	if (ImGui::Begin("##EmberNotice", nullptr, OverlayFlags()))
	{
		clicked = ImGui::InvisibleButton("##ShowNotification", size);
		auto* draw = ImGui::GetWindowDrawList();
		const bool hovered = ImGui::IsItemHovered();
		const auto background = ImGui::GetColorU32(hovered ? ImGuiCol_HeaderHovered : ImGuiCol_PopupBg);
		draw->AddRectFilled(pos, pos + size, background, em * .5f);
		const auto accent = ImGui::GetColorU32(pending ? EditorTheme::Warning : EditorTheme::Success);
		draw->AddCircleFilled(pos + ImVec2(em, size.y * .5f), em * .28f, accent);
		const auto label = pos + ImVec2(em * 1.8f, (size.y - em) * .5f);
		const float right = pos.x + width - em * .6f;
		if (right > label.x)
		{
			ImGui::RenderTextEllipsis(draw, label, {right, label.y + em}, right, title.data(), title.data() + title.size(), nullptr);
		}
		if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	}
	ImGui::End();
	ImGui::PopStyleVar();
	if (clicked) chat.OpenNotification();
	return clicked;
}
