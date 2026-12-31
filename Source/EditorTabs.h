#pragma once

#include "ImGuiUtilities.h"

#include <vector>

class AssetEditor;

// The tabs above the main window. They switch between the Scene and the asset editors docked there.
class EditorTabs
{
public:
	void Add(AssetEditor& editor) { editors.push_back(&editor); }
	const std::vector<AssetEditor*>& Editors() const { return editors; }

	// Reserves the room below the toolbar. Draw it before the windows that start under it.
	// The first tab has the name of the view. Play hides the editors, which return on Stop.
	void Draw(const char* view, bool playing);
	// The view should take the focus back after a click here.
	bool TookFocus() const;
	// An editor in its own window docks when the user drops it on the tabs. Call it after the windows.
	void DropTarget();

	// The editor that covers the Scene, or null.
	AssetEditor* Front() const;
	// Null shows the Scene.
	void Show(AssetEditor* editor);
	// The editor that gets the keyboard, or null when it goes to another window.
	AssetEditor* Focused() const;

private:
	void DrawTab(AssetEditor* editor);

	std::vector<AssetEditor*> editors;
	AssetEditor* front = nullptr;
	AssetEditor* dropped = nullptr;
	// ImGui keeps its own selection, so tell it when the program picks a tab.
	bool select = false;
};
