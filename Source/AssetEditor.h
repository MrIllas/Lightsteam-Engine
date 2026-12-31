#pragma once

#include "Window.h"
#include "Nlohmann/json.hpp"

#include <functional>
#include <string>
#include <vector>

namespace pugi
{
	class xml_node;
}

// The base of a window that edits one kind of asset with its own panels, saving and undo.
// It fills the main window from a tab beside the Scene, or floats in a window of its own.
class AssetEditor : public Window
{
public:
	using Json = nlohmann::ordered_json;

	explicit AssetEditor(const char* title);

	void Update() final;
	bool Backdrop() const override { return docked; }
	bool Unsaved() const override { return unsaved; }
	void ResetLayout() override { layoutReset = true; }

	// Name of the open asset, for the tab.
	virtual std::string AssetName() const = 0;
	// Opens the last asset again. Returns false when there is none.
	virtual bool Reopen() = 0;
	virtual void LoadSettings(const pugi::xml_node& settings);
	virtual void SaveSettings(pugi::xml_node settings) const;

	// Closes the editor. Unsaved changes are asked about first.
	void Close();
	// Runs the next step once the user saved or discarded the changes.
	void Settle(std::function<void()> next);
	// Asks about unsaved changes and reports failed saves. Call it once per frame, outside other windows.
	void Dialogs();

	bool Save();
	void Undo();
	void Redo();
	void Shortcuts();
	void HistoryMenu();

	bool Docked() const { return docked; }
	void Dock();
	// Leaves the tab strip. A dragged editor keeps following the mouse.
	void Float(ImVec2 position, bool dragged);
	bool Dragged() const;
	// True for the window of this editor and everything inside it.
	bool Owns(const ImGuiWindow* window) const;

	// The space in the main window that the docked panels, Ember Chat and the Library leave.
	ImRect area;
	bool chatOpen = false;
	std::function<void()> toggleChat;

protected:
	void AddPanel(const char* title, std::function<void()> draw, ImGuiWindowFlags flags = 0);
	void DockPanel(const char* title, ImGuiID node) const;
	virtual void BuildLayout(ImGuiID root) = 0;
	// Buttons after Save on the toolbar.
	virtual void DrawTools() = 0;
	// Runs before the panels, also while the editor is clipped.
	virtual void BeginFrame() {}
	virtual void Keys() {}

	virtual bool CanSave() const { return true; }
	// Writes the document. Throws when that fails.
	virtual void Write() = 0;
	// Undo, redo or discarding replaced the document.
	virtual void DocumentChanged() = 0;
	// The change goes on, so do not add it to the history yet.
	virtual bool Changing() const { return false; }

	// Call it for a newly opened asset. Clears the history.
	void SetDocument(Json opened);
	// Call it after changing the document. The history gets one step when the user lets go.
	void Edited() { edited = true; }

	// Everything that Save writes and Undo restores.
	Json document;

private:
	struct Panel
	{
		const char* title;
		std::string window;
		std::function<void()> draw;
		ImGuiWindowFlags flags;
		bool open = true;
		// The dock node that the panel moves to the next time it draws.
		ImGuiID dockTo = 0;
		AddMenu menu;
	};

	bool BeginFloating();
	void DrawHeader();
	void DrawToolbar();
	void DrawDockSpace();
	void DrawPanels();
	void DrawPanelMenu(Panel& panel);
	// The panels of this editor that are not in the tab bar of the dock node.
	AddMenu::Entries Addable(const ImGuiDockNode& node);
	void Record();
	void Restore(std::vector<Json>& from, std::vector<Json>& to);
	void Discard();
	std::string PanelName(const char* title) const;

	std::vector<Panel> panels;
	ImGuiWindowClass panelClass;
	bool layoutReset = false;

	bool docked = true;
	ImVec2 floatingSize{1280, 760};
	ImVec2 floatingPos;
	bool moveToMouse = false, followMouse = false;

	Json recorded, saved;
	std::vector<Json> undone, done;
	bool edited = false, unsaved = false;

	std::function<void()> afterSettling;
	bool asking = false;
	std::string error;
};
