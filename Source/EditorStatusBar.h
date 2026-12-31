#pragma once

#include "ImGui/imgui.h"

// A thin bar along the bottom of the editor. It opens the Library on the left and shows background tasks on the right.
class EditorStatusBar
{
public:
	static float Height();

	// Reserves the bottom edge. Draw it before the windows that end above it.
	// Returns true when the user clicks Library.
	bool Draw(bool libraryOpen);
	// Draws the open task list at the bottom right of the room that the inset leaves. Returns the height it takes.
	float DrawTaskList(ImVec2 inset);
	// The view should take the focus back after a click here.
	bool TookFocus() const;
	// Covers a drawer that slides out from under the bar.
	void Raise() const;
	// Closes the task list after a click outside it, like a menu. Call it after Draw. Returns true when it did.
	bool DismissTasks();
	void CloseTasks() { tasksOpen = false; }

private:
	bool DrawLibrary(bool open, float& width);
	void DrawTasks(float room);

	bool tasksOpen = false;
	bool tasksHovered = false;
};
