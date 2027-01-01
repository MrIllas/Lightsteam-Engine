#pragma once

#include "Tools/ImGuiUtilities.h"

class WindowAIChat;
class WindowConsole;

class EditorOverlays
{
public:
	enum class Tool
	{
		None,
		Find,
		Inspector,
		Ember,
		Library
	};

	// F1 opens the wheel in any editor window. Space does the same while the mouse is over the Scene.
	Tool Radial(bool allowOpen, bool overScene, bool find, bool inspector, bool emberOpen, bool library, WindowAIChat& chat, bool importing);
	bool RadialOpen() const;
	// Both stay in the upper corners of the room.
	void Console(WindowConsole& console, const ImRect& room);
	bool EmberNotice(WindowAIChat& chat, const ImRect& room);

private:
	int OverlayFlags() const;
	bool radialOpen = false;
	bool holding = false;
	ImGuiKey openedBy = ImGuiKey_None;
	ImGuiID openedIn = 0;
	double pressedAt = 0;
	ImVec2 anchor;
};
