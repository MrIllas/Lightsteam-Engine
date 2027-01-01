#pragma once

#include "Tools/ImGuiUtilities.h"

// A thin bar along the bottom of the editor. It opens the Library and Console on the left and shows background tasks on the right.
class EditorStatusBar
{
public:
	enum class Action
	{
		None,
		Library,
		Console
	};

	static float Height();

	// Reserves the bottom edge. Draw it before the windows that end above it.
	// Returns the button that the user clicked.
	Action Draw(bool libraryOpen, bool consoleOpen);
	// Draws the open task list at the bottom right of the view. Returns the height it takes.
	float DrawTaskList(const ImRect& view);
	// The view should take the focus back after a click here.
	bool TookFocus() const;
	// Covers a drawer that slides out from under the bar.
	void Raise() const;
	// Closes the task list after a click outside it, like a menu. Call it after Draw. Returns true when it did.
	bool DismissTasks();
	void CloseTasks();

private:
	bool DrawButton(const char* label, bool open, float x, float& width);
	void DrawTasks(float room);

	bool tasksOpen = false;
	bool tasksHovered = false;
};
