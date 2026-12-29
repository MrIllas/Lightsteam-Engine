#pragma once

#include "ImGui/imgui.h"

class WindowAIChat;
class WindowConsole;

class EditorOverlays
{
public:
	enum class Tool
	{
		None,
		Hierarchy,
		Inspector,
		Ember,
		Library
	};

	Tool Radial(bool allowOpen, bool hierarchy, bool inspector, bool emberOpen, bool library, WindowAIChat& chat, bool importing);
	bool RadialOpen() const;
	void Console(WindowConsole& console, bool menuVisible);
	bool EmberNotice(WindowAIChat& chat, bool menuVisible);

private:
	bool radialOpen = false;
	bool holding = false;
	double pressedAt = 0;
	ImVec2 anchor;
};
