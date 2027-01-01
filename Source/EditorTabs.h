#pragma once

#include "ImGuiUtilities.h"

#include <vector>

class PanelEditor;

// The tabs above the main window. They switch between the Scene and the editors docked there.
class EditorTabs
{
public:
	void Add(PanelEditor& editor) { editors.push_back(&editor); }
	const std::vector<PanelEditor*>& Editors() const { return editors; }

	// Reserves the room below the toolbar. Draw it before the windows that start under it.
	// The first tab has the name of the view. Play hides the editors, which return on Stop.
	void Draw(const char* view, bool playing);
	// The view should take the focus back after a click here.
	bool TookFocus() const;
	// An editor in its own window docks when the user drops it on the tabs. Call it after the windows.
	void DropTarget();

	// The editor that covers the Scene, or null.
	PanelEditor* Front() const;
	// Null shows the Scene.
	void Show(PanelEditor* editor);
	// Menus and the command palette keep the last content window as their undo target.
	void UpdateFocus(bool playing);
	PanelEditor* Focused() const;

private:
	void DrawTab(PanelEditor* editor);

	std::vector<PanelEditor*> editors;
	PanelEditor* front = nullptr;
	PanelEditor* focused = nullptr;
	PanelEditor* dropped = nullptr;
	// ImGui keeps its own selection, so tell it when the program picks a tab.
	bool select = false;
};
