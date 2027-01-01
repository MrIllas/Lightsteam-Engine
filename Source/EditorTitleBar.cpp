#define IMGUI_DEFINE_MATH_OPERATORS
#include "EditorTitleBar.h"
#include "EditorDrawer.h"
#include "EditorLogo.h"
#include <ImGui/imgui_internal.h>
#include <CommCtrl.h>
#include <utility>

#pragma comment(lib, "Comctl32.lib")

namespace
{
	enum class Control
	{
		Minimize,
		Maximize,
		Restore,
		Close
	};

	bool Button(Control control, const char* label, ImVec2 position, ImVec2 size)
	{
		ImGui::SetCursorScreenPos(position);
		const bool pressed = ImGui::InvisibleButton(label, size);
		const bool hovered = ImGui::IsItemHovered();
		const bool active = ImGui::IsItemActive();
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const bool close = control == Control::Close;
		if (hovered || active)
		{
			const ImU32 background =
				close ? IM_COL32(207, 43, 54, 255) : ImGui::GetColorU32(active ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered);
			draw->AddRectFilled(position, position + size, background);
		}
		const ImU32 ink = close && hovered ? IM_COL32_WHITE : ImGui::GetColorU32(ImGuiCol_Text);
		const ImVec2 center = ImTrunc(position + size * .5f);
		const float r = ImTrunc(size.y * .16f);
		const ImVec2 corner(r, r);
		switch (control)
		{
			case Control::Minimize:
				draw->AddLine(center - ImVec2(r, 0), center + ImVec2(r, 0), ink);
				break;
			case Control::Maximize:
				draw->AddRect(center - corner, center + corner, ink);
				break;
			case Control::Restore:
				draw->AddRect(center - corner + ImVec2(0, 2), center + corner - ImVec2(2, 0), ink);
				draw->AddLine(center - corner + ImVec2(2, 0), center + ImVec2(r, -r), ink);
				draw->AddLine(center + ImVec2(r, -r), center + corner - ImVec2(0, 2), ink);
				break;
			case Control::Close:
				draw->AddLine(center - corner, center + corner, ink, 1.3f);
				draw->AddLine(center + ImVec2(-r, r), center + ImVec2(r, -r), ink, 1.3f);
				break;
		}
		ImGui::SetItemTooltip("%s", label);
		return pressed;
	}

	float Logo(float height)
	{
		const float side = ImTrunc(height * .76f);
		const ImVec2 logo = ImGui::GetWindowPos() + ImVec2(10, ImTrunc((height - side) * .5f));
		if (const ImTextureID icon = ImGui::GetLabelIcon("Lightsteam.Logo"))
		{
			ImGui::GetWindowDrawList()->AddImage(icon, logo, logo + ImVec2(side, side));
		}
		return side + 22;
	}

	void Title(std::string_view title, const ImRect& room)
	{
		const ImVec2 low = room.Min + ImVec2(10, 0);
		const ImVec2 high = room.Max - ImVec2(16, 0);
		if (!title.empty() && high.x > low.x + 24)
		{
			const float textWidth = ImGui::CalcTextSize(title.data(), title.data() + title.size()).x;
			const ImVec2 pos(ImMax(low.x, high.x - textWidth), room.Min.y + ImTrunc((room.GetHeight() - ImGui::GetFontSize()) * .5f));
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetColorU32(ImGuiCol_Text, .82f));
			ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, high, high.x, title.data(), title.data() + title.size(), nullptr);
			ImGui::PopStyleColor();
		}
	}

	HWND Handle(SDL_Window* window)
	{
		return static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
	}

	void ConfigureEditorWindow(SDL_Window* window)
	{
		// ImGui suppresses the caption style for its borderless popups. Use the same
		// native style as the main window so Windows provides snap and drag-to-restore.
		constexpr const char* hint = "SDL_BORDERLESS_WINDOWED_STYLE";
		const bool suppressed = !SDL_GetHintBoolean(hint, true);
		if (suppressed)
			SDL_SetHint(hint, "1");
		SDL_SetWindowResizable(window, true);
		if (suppressed)
			SDL_SetHint(hint, "0");
		SDL_SetWindowMinimumSize(window, 640, 360);
		EditorLogo::SetWindowIcon(window);
	}

	EditorTitleBar::Action Controls(SDL_Window* window, float width, float height)
	{
		using Action = EditorTitleBar::Action;
		Action action = Action::None;
		if (window && width > 0)
		{
			const ImVec2 origin = ImGui::GetWindowPos();
			const float buttons = ImGui::GetWindowWidth() - 3 * width;
			const ImVec2 button(width, height);
			const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
			const bool fullscreen = flags & SDL_WINDOW_FULLSCREEN;
			const bool restore = fullscreen || (flags & SDL_WINDOW_MAXIMIZED);
			if (Button(Control::Minimize, "Minimize", origin + ImVec2(buttons, 0), button))
				SDL_MinimizeWindow(window);
			ImGui::BeginDisabled(!restore && !(flags & SDL_WINDOW_RESIZABLE));
			if (Button(restore ? Control::Restore : Control::Maximize, restore ? "Restore" : "Maximize", origin + ImVec2(buttons + width, 0),
					button))
			{
				if (fullscreen)
					action = Action::RestoreFullscreen;
				else if (restore)
					SDL_RestoreWindow(window);
				else
					SDL_MaximizeWindow(window);
			}
			ImGui::EndDisabled();
			if (Button(Control::Close, "Close", origin + ImVec2(buttons + 2 * width, 0), button))
				action = Action::Close;
		}
		return action;
	}
}

EditorTitleBar::EditorTitleBar(Host host) : host(host)
{
}

EditorTitleBar::~EditorTitleBar()
{
	Detach();
}

void EditorTitleBar::Attach(SDL_Window* target)
{
	const SDL_WindowID id = target ? SDL_GetWindowID(target) : 0;
	if (windowId == id)
		return;
	Detach();
	if (!target)
		return;

	windowId = id;
	if (host == Host::Dockable)
	{
		ConfigureEditorWindow(target);
		if (!SetWindowSubclass(Handle(target), WatchMove, 1, reinterpret_cast<DWORD_PTR>(this)))
		{
			SDL_Log("Cannot watch editor drops on the tab strip");
		}
	}
	if (!SDL_SetWindowHitTest(target, HitTest, this))
	{
		SDL_Log("Custom title bar unavailable: %s", SDL_GetError());
		SDL_SetWindowBordered(target, true);
	}
}

void EditorTitleBar::Detach()
{
	if (windowId)
	{
		if (SDL_Window* target = SDL_GetWindowFromID(windowId))
		{
			SDL_SetWindowHitTest(target, nullptr, nullptr);
			if (host == Host::Dockable)
				RemoveWindowSubclass(Handle(target), WatchMove, 1);
		}
	}
	windowId = 0;
	caption = {};
	moving = false;
	drop.reset();
}

// Windows owns the move loop. Record the release for the next editor frame,
// without docking inside the window procedure or treating resizes as drops.
LRESULT CALLBACK EditorTitleBar::WatchMove(HWND handle, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
	EditorTitleBar& bar = *reinterpret_cast<EditorTitleBar*>(data);
	if (message == WM_MOVING)
		bar.moving = true;
	else if (message == WM_CANCELMODE)
		bar.moving = false;
	else if (message == WM_EXITSIZEMOVE && std::exchange(bar.moving, false))
	{
		POINT cursor;
		if (GetCursorPos(&cursor))
			bar.drop = SDL_Point{int(cursor.x), int(cursor.y)};
	}
	else if (message == WM_NCDESTROY)
	{
		RemoveWindowSubclass(handle, WatchMove, id);
		bar.windowId = 0;
		bar.moving = false;
		bar.drop.reset();
	}
	return DefSubclassProc(handle, message, wParam, lParam);
}

std::optional<SDL_Point> EditorTitleBar::TakeDrop()
{
	return std::exchange(drop, std::nullopt);
}

SDL_HitTestResult SDLCALL EditorTitleBar::HitTest(SDL_Window* window, const SDL_Point* point, void* data)
{
	const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
	if (flags & SDL_WINDOW_FULLSCREEN)
		return SDL_HITTEST_NORMAL;
	if ((flags & SDL_WINDOW_RESIZABLE) && !(flags & SDL_WINDOW_MAXIMIZED))
	{
		int width = 0, height = 0;
		SDL_GetWindowSize(window, &width, &height);
		constexpr int edge = 5;
		const bool left = point->x < edge;
		const bool right = point->x >= width - edge;
		if (point->y < edge)
		{
			if (left)
				return SDL_HITTEST_RESIZE_TOPLEFT;
			if (right)
				return SDL_HITTEST_RESIZE_TOPRIGHT;
			return SDL_HITTEST_RESIZE_TOP;
		}
		if (point->y >= height - edge)
		{
			if (left)
				return SDL_HITTEST_RESIZE_BOTTOMLEFT;
			if (right)
				return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
			return SDL_HITTEST_RESIZE_BOTTOM;
		}
		if (left)
			return SDL_HITTEST_RESIZE_LEFT;
		if (right)
			return SDL_HITTEST_RESIZE_RIGHT;
	}
	const EditorTitleBar& bar = *static_cast<const EditorTitleBar*>(data);
	return SDL_PointInRect(point, &bar.caption) ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
}

float EditorTitleBar::Height()
{
	return ImGui::GetFontSize() + 2 * ImTrunc(ImGui::GetFontSize() * .75f);
}

bool EditorTitleBar::Begin()
{
	const float height = Height();
	if (host == Host::Main)
	{
		ImGui::PushStyleVarY(ImGuiStyleVar_FramePadding, (height - ImGui::GetFontSize()) * .5f);
		const bool visible = ImGui::BeginMainMenuBar();
		ImGui::PopStyleVar();
		if (!visible)
			return false;
	}
	else if (!ImGui::BeginMenuBar())
		return false;

	const ImVec2 origin = ImGui::GetWindowPos();
	const float width = ImTrunc(height * 1.45f);
	const float options = host == Host::Dockable ? ImGui::GetFrameHeight() + 16 : 0;
	const float right = ImMax(0.f, ImGui::GetWindowWidth() - 3 * width - options);
	ImGui::SetCursorPosX(Logo(height));
	if (host == Host::Dockable)
		ImGui::SetCursorPosY(ImTrunc((height - ImGui::GetFrameHeight()) * .5f));
	ImGui::PushClipRect(origin, origin + ImVec2(right, height), true);
	return true;
}

EditorTitleBar::Action EditorTitleBar::End(std::string_view title)
{
	ImGui::PopClipRect();
	SDL_Window* window = windowId ? SDL_GetWindowFromID(windowId) : nullptr;
	const SDL_WindowFlags flags = window ? SDL_GetWindowFlags(window) : 0;
	const bool controls = flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS);
	const ImVec2 origin = ImGui::GetWindowPos();
	const float height = Height();
	const float width = ImTrunc(height * 1.45f);
	const float left = ImGui::GetCursorPosX() + ImGui::GetStyle().ItemSpacing.x;
	const float right = ImGui::GetWindowWidth() - (controls ? 3 * width : 0);
	ImRect room(origin + ImVec2(left, 0), origin + ImVec2(right, height));
	Action action = Action::None;
	if (host == Host::Dockable)
	{
		room.Max.x -= 6;
		if (EditorDrawer::OptionsButton(room))
			action = Action::Options;
	}
	else
	{
		constexpr std::string_view suffix = " - Lightsteam Engine";
		if (title.ends_with(suffix))
			title.remove_suffix(suffix.size());
	}

	caption = {int(left), 0, int(room.GetWidth()), int(height)};
	if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
		caption.w = 0;
	Title(title, room);
	const Action control = controls ? Controls(window, width, height) : Action::None;
	if (host == Host::Main)
		ImGui::EndMainMenuBar();
	else
		ImGui::EndMenuBar();
	return control == Action::None ? action : control;
}
