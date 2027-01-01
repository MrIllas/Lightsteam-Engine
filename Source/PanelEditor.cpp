#define IMGUI_DEFINE_MATH_OPERATORS
#include "PanelEditor.h"
#include "EditorDrawer.h"
#include "External/PugiXml/src/pugixml.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
	constexpr ImGuiWindowFlags barFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

	SDL_Window* FloatingWindow(const ImGuiWindow* host)
	{
		if (!host || !host->ViewportOwned || !host->Viewport || !host->Viewport->PlatformHandle)
			return nullptr;
		const SDL_WindowID id = SDL_WindowID(reinterpret_cast<uintptr_t>(host->Viewport->PlatformHandle));
		return SDL_GetWindowFromID(id);
	}
}

PanelEditor::PanelEditor(const char* title) : Window(false)
{
	name = title;
	// Panels only dock beside panels of the same editor.
	panelClass.ClassId = ImHashStr(title);
	panelClass.DockingAllowUnclassed = false;
	panelClass.DockingAlwaysTabBar = true;
	panelClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoCloseButton;
}

void PanelEditor::Update()
{
	BeginFrame();
	const bool visible = docked ? BeginEditorBackdrop(name.c_str(), area) : BeginFloating();
	if (visible)
	{
		if (docked)
			DrawToolbar();
		else
			DrawHeader();
		DrawEditorOptions();
		DrawDockSpace();
		DrawPanels();
		DrawDialogs();
	}
	ImGui::End();
}

bool PanelEditor::BeginFloating()
{
	ImGuiWindowClass floating;
	floating.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge | ImGuiViewportFlags_NoDecoration;
	floating.ViewportFlagsOverrideClear = ImGuiViewportFlags_NoTaskBarIcon;
	floating.ParentViewportId = 0;
	ImGui::SetNextWindowClass(&floating);
	const ImVec2 room = ImGui::GetMainViewport()->WorkSize;
	if (moveToMouse)
	{
		ImGui::SetNextWindowPos(floatingPos);
		ImGui::SetNextWindowFocus();
	}
	ImGui::SetNextWindowSize(ImMin(floatingSize, room), moveToMouse ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints({640, 360}, {FLT_MAX, FLT_MAX});
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_MenuBar |
		ImGuiWindowFlags_NoResize | barFlags;
	// Only the initial tear-off is an ImGui drag. Windows handles the caption and edges.
	if (!followMouse && !Dragged())
		flags |= ImGuiWindowFlags_NoMove;
	SDL_Window* target = FloatingWindow(ImGui::FindWindowByName(name.c_str()));
	const bool expanded = target && (SDL_GetWindowFlags(target) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN));
	if (expanded)
	{
		// Keep the full top edge clickable, including the corners.
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	}
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
	ImGui::PushStyleVarY(ImGuiStyleVar_FramePadding, (EditorTitleBar::Height() - ImGui::GetFontSize()) * .5f);
	bool open = true;
	const bool visible = ImGui::Begin(name.c_str(), &open, flags);
	ImGui::PopStyleVar(expanded ? 3 : 2);
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (!open)
	{
		// A cancelled close must leave the editor's individual panels open.
		window->Viewport->PlatformRequestClose = false;
		Close();
	}
	if (followMouse)
	{
		// The tab that the user dragged is gone. Hand the drag over to the window.
		ImGui::StartMouseMovingWindow(window);
		ImGui::GetCurrentContext()->ActiveIdClickOffset = ImGui::GetMousePos() - floatingPos;
	}
	moveToMouse = followMouse = false;
	return visible;
}

void PanelEditor::DrawHeader()
{
	const ImGuiWindow* host = ImGui::GetCurrentWindow();
	SDL_Window* target = FloatingWindow(host);
	titleBar.Attach(target);
	if (!titleBar.Begin())
		return;
	if (target && !(SDL_GetWindowFlags(target) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)))
	{
		floatingSize = host->SizeFull;
	}

	DrawTools();
	const std::string title = TabName() + (Unsaved() ? " *" : "");
	const EditorTitleBar::Action action = titleBar.End(title);
	if (action == EditorTitleBar::Action::Options)
		ImGui::OpenPopup("##EditorOptions");
	else if (action == EditorTitleBar::Action::Close)
		Close();
	else if (action == EditorTitleBar::Action::RestoreFullscreen)
		SDL_SetWindowFullscreen(target, false);
}

void PanelEditor::DrawToolbar()
{
	bool options = false;
	const float frame = ImGui::GetFrameHeight();
	const float height = ImTrunc(frame * 4 / 3);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
	if (ImGui::BeginChild("##Toolbar", {0, height}, 0, barFlags))
	{
		const ImVec2 size = ImGui::GetWindowSize();
		const float top = ImTrunc((height - frame) * .5f);
		ImGui::SetCursorPos({8, top});
		DrawTools();
		if (HasOptions())
		{
			ImRect room = ImGui::GetCurrentWindow()->Rect();
			room.Max.x -= 6;
			options = EditorDrawer::OptionsButton(room);
		}
		const ImVec2 bottom = ImGui::GetWindowPos() + ImVec2(0, height - 1);
		ImGui::GetWindowDrawList()->AddRectFilled(bottom, bottom + ImVec2(size.x, 1), ImGui::GetColorU32(ImGuiCol_Border));
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();
	ImGui::SetCursorPos({0, ImGui::GetItemRectMax().y - ImGui::GetWindowPos().y});
	if (options)
		ImGui::OpenPopup("##EditorOptions");
}

void PanelEditor::DrawEditorOptions()
{
	if (!ImGui::BeginPopup("##EditorOptions"))
		return;
	if (HasOptions())
	{
		DrawOptions();
		if (!docked)
			ImGui::Separator();
	}
	if (!docked)
	{
		if (ImGui::MenuItem("Move to Main Window"))
			Dock();
		if (ImGui::MenuItem("Close"))
			Close();
	}
	ImGui::EndPopup();
}

void PanelEditor::DrawDockSpace()
{
	const ImGuiID root = ImHashStr((name + "/Panels").c_str());
	const ImVec2 size = ImMax(ImGui::GetContentRegionAvail(), ImVec2(1, 1));
	if (layoutReset || !ImGui::DockBuilderGetNode(root))
	{
		ImGui::DockBuilderRemoveNode(root);
		ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
		ImGui::DockBuilderSetNodeSize(root, size);
		BuildLayout(root);
		ImGui::DockBuilderFinish(root);
		if (layoutReset)
		{
			for (Panel& panel : panels)
			{
				panel.open = true;
				panel.dockTo = 0;
			}
		}
		layoutReset = false;
	}
	ImGui::DockSpace(root, size, 0, &panelClass);
}

std::string PanelEditor::PanelName(const char* title) const
{
	return std::string(title) + "##" + name;
}

void PanelEditor::AddPanel(const char* title, std::function<void()> draw, ImGuiWindowFlags flags)
{
	panels.push_back({title, PanelName(title), std::move(draw), flags});
}

void PanelEditor::DockPanel(const char* title, ImGuiID node) const
{
	ImGui::DockBuilderDockWindow(PanelName(title).c_str(), node);
}

void PanelEditor::RevealPanel(const char* title)
{
	for (Panel& panel : panels)
	{
		if (panel.window != PanelName(title))
			continue;
		panel.open = true;
		panel.focus = true;
		return;
	}
}

void PanelEditor::DrawPanels()
{
	// The last panel stays, because its tab bar has the button that brings the others back.
	const bool closable = std::ranges::count_if(panels, &Panel::open) > 1;
	for (Panel& panel : panels)
	{
		if (!panel.open)
			continue;
		ImGui::SetNextWindowClass(&panelClass);
		ImGui::SetNextWindowSize({360, 420}, ImGuiCond_FirstUseEver);
		if (std::exchange(panel.focus, false))
			ImGui::SetNextWindowFocus();
		if (panel.dockTo)
		{
			ImGui::SetNextWindowDockID(std::exchange(panel.dockTo, 0));
			ImGui::SetNextWindowFocus();
		}
		if (ImGui::Begin(panel.window.c_str(), closable ? &panel.open : nullptr, panel.flags | ImGuiWindowFlags_NoFocusOnAppearing))
		{
			DrawPanelMenu(panel);
			panel.draw();
		}
		ImGui::End();
	}
}

void PanelEditor::DrawPanelMenu(Panel& panel)
{
	bool pressed = false;
	if (const ImGuiTabBar* bar = ImGui::BeginWindowTabBar())
	{
		pressed = panel.menu.TabButton(*bar);
		ImGui::DockNodeEndAmendTabBar();
	}
	// The panel can have an add menu of its own.
	ImGui::PushID("Panels");
	if (pressed)
		panel.menu.Open();
	const ImGuiDockNode* node = ImGui::GetWindowDockNode();
	if (node)
		panel.menu.Draw([this, node]
		{
			return Addable(*node);
		});
	ImGui::PopID();
}

AddMenu::Entries PanelEditor::Addable(const ImGuiDockNode& node)
{
	AddMenu::Entries entries;
	for (Panel& panel : panels)
	{
		if (panel.open)
			continue;
		AddMenu::Entry entry{panel.title, panel.title};
		entry.add = [&panel, id = node.ID]
		{
			panel.open = true;
			panel.dockTo = id;
		};
		entries.push_back(std::move(entry));
	}
	return entries;
}

void PanelEditor::Dock()
{
	titleBar.Detach();
	docked = true;
	if (selectTab)
		selectTab();
}

void PanelEditor::Float(ImVec2 position, bool dragged)
{
	docked = false;
	floatingPos = position;
	moveToMouse = true;
	followMouse = dragged;
}

bool PanelEditor::Dragged() const
{
	const ImGuiWindow* moving = ImGui::GetCurrentContext()->MovingWindow;
	return !docked && moving && moving->RootWindowDockTree == ImGui::FindWindowByName(name.c_str());
}

bool PanelEditor::DroppedOn(const ImRect& strip)
{
	const std::optional<SDL_Point> point = titleBar.TakeDrop();
	return point && !docked && enabled && strip.Contains(ImVec2(float(point->x), float(point->y)));
}

bool PanelEditor::Owns(const ImGuiWindow* window) const
{
	if (!window)
		return false;
	const ImGuiWindow* root = window->RootWindowDockTree;
	if (root == ImGui::FindWindowByName(name.c_str()))
		return true;
	for (const Panel& panel : panels)
	{
		// The user can also drag a panel out of the editor.
		const ImGuiWindow* floating = ImGui::FindWindowByName(panel.window.c_str());
		if (floating && floating->RootWindowDockTree == root)
			return true;
	}
	return false;
}

void PanelEditor::LoadSettings(const pugi::xml_node& settings)
{
	docked = !settings.attribute("floating").as_bool();
	const ImVec2 size(settings.attribute("width").as_float(), settings.attribute("height").as_float());
	if (std::isfinite(size.x) && std::isfinite(size.y) && size.x >= 1 && size.y >= 1)
		floatingSize = size;
	const std::string closed = settings.attribute("closed").as_string();
	for (Panel& panel : panels)
		panel.open = !closed.contains(std::string(";") + panel.title + ";");
	if (!panels.empty() && std::ranges::none_of(panels, &Panel::open))
		panels.front().open = true;
	// A tab in the main window waits until the user opens it again.
	if (docked)
		enabled = false;
}

void PanelEditor::SaveSettings(pugi::xml_node settings) const
{
	for (const char* attribute : {"floating", "width", "height", "closed"})
	{
		if (!settings.attribute(attribute))
			settings.append_attribute(attribute);
	}
	settings.attribute("floating") = !docked;
	settings.attribute("width") = floatingSize.x;
	settings.attribute("height") = floatingSize.y;
	std::string closed = ";";
	for (const Panel& panel : panels)
	{
		if (!panel.open)
			closed += std::string(panel.title) + ";";
	}
	settings.attribute("closed") = closed.c_str();
}

bool PanelEditor::Backdrop() const
{
	return docked;
}

void PanelEditor::ResetLayout()
{
	layoutReset = true;
}

std::string PanelEditor::TabName() const
{
	return name;
}

bool PanelEditor::Reopen()
{
	return true;
}

void PanelEditor::Close()
{
	enabled = false;
}

bool PanelEditor::Docked() const
{
	return docked;
}

void PanelEditor::BeginFrame()
{
}

void PanelEditor::DrawDialogs()
{
}
