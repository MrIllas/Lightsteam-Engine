#pragma once

#include "Window.h"

// Slides a tool in from an edge of the editor. The tool draws itself and decides how much room it takes.
class EditorDrawer
{
public:
	// Thickness of the edge that resizes a drawer.
	static constexpr float Grip = 5.f;

	static float HeaderHeight();
	// Begins the tool's window without docking, moving or saving it. Call End even when it returns false.
	static bool Begin(const Window& tool);
	// Draws the title bar and returns the room left for the title.
	static ImRect DrawHeader(const char* icon);
	// Takes its place from the end of the title's room.
	static bool OptionsButton(ImRect& room, const char* tooltip);
	// Returns true while the user drags the top or left edge of the window.
	static bool DragEdge(ImGuiDir edge);

	void Slide(float target);
	void Reset();

	// Visible part of the drawer, from zero to one.
	float visible = 0;
	// Set on the frame where the drawer leaves its edge.
	bool opening = false;

private:
	float start = 0;
	float target = 0;
	float progress = 0;
};
