#pragma once

// #include "ImGui/imgui.h"
#include "AddMenu.h"
#include "ImGuiUtilities.h"

#include <functional>
#include <string>

// Fills an area of the main window behind the other tools. Call End even when the viewport is clipped.
bool BeginEditorBackdrop(const char* name, const ImRect& area);

class Window
{
public:
	Window(bool enabled = false)
	{
		name = "NONE";
		this->enabled = enabled;
	};
	virtual ~Window() {};

	virtual void Start() {};

	virtual void Update() {};

	// Windows with their own entries in the options menu override both.
	virtual bool HasOptions() const { return false; }
	virtual void DrawOptions() {}

	bool BeginWindow(ImGuiWindowFlags flags = 0, ImVec2 padding = ImGui::GetStyle().WindowPadding);

	// Moves the window to a tab of the dock node the next time it draws.
	void DockTo(ImGuiID node) { dockTo = node; }

	// Opt in after resolving this frame's selection. Returns true when the lock changes.
	bool DrawLock(bool& locked, bool canLock);

	// The window fills the editor behind the other tools, so hiding tools leaves it alone.
	virtual bool Backdrop() const { return false; }

	// Has changes that closing the window would lose.
	virtual bool Unsaved() const { return false; }

	// Returns the panels inside the window to their first places.
	virtual void ResetLayout() {}

	// XML element names cannot contain the spaces used in window titles.
	virtual const char* SettingsKey() const { return name.c_str(); }

public:
	bool enabled = false;

	// Closed temporarily behind a maximized panel. See PanelMaximizer.
	bool hidden = false;

	// Leaves a small triangle in the corner instead of the tab bar. Windows that share tabs always show it.
	bool tabBarHidden = false;

	// Reopen without taking the focus.
	bool keepFocus = false;

	std::string name = "EmptyWindow";

	// The panels that the + of the tab bar offers. Without it, the bar has no +.
	std::function<AddMenu::Entries(const Window&)> addable;

private:
	void DrawOptionsMenu(bool sharesTabs);

	AddMenu panelMenu;
	ImGuiID dockTo = 0;
};
