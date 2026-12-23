#pragma once

//#include "ImGui/imgui.h"
#include "ImGuiUtilities.h"

#include <string>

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

	virtual void Update(){};

	virtual void DrawOptions() { ImGui::EmptyWindowOptions(); }

	bool BeginWindow(ImGuiWindowFlags flags = 0, ImVec2 padding = ImGui::GetStyle().WindowPadding)
	{
		if (keepFocus) flags |= ImGuiWindowFlags_NoFocusOnAppearing;
		keepFocus = false;
		return ImGui::BeginEditorWindow(name.c_str(), &enabled, flags, [this] { DrawOptions(); }, padding);
	}

	// XML element names cannot contain the spaces used in window titles.
	virtual const char* SettingsKey() const { return name.c_str(); }

public:

	bool enabled = false;

	// Closed temporarily behind a maximized panel. See PanelMaximizer.
	bool hidden = false;

	// Reopen without taking the focus.
	bool keepFocus = false;

	std::string name = "EmptyWindow";

};

