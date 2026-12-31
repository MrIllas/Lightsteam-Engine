#pragma once

// #include "ImGui/imgui.h"
#include "ImGuiUtilities.h"

#include <string>

// Fills the editor except for the inset on the right and at the bottom. Call End even when the viewport is clipped.
bool BeginEditorBackdrop(const char* name, ImVec2 inset);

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

	// Opt in after resolving this frame's selection. Returns true when the lock changes.
	bool DrawLock(bool& locked, bool canLock);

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

private:
	void DrawOptionsMenu(bool sharesTabs);
};
