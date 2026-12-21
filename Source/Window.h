#pragma once

//#include "ImGui/imgui.h"
#include "ImGuiUtils.h"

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

	// XML element names cannot contain the spaces used in window titles.
	virtual const char* SettingsKey() const { return name.c_str(); }

public:

	bool enabled = false;

	std::string name = "EmptyWindow";

};

