#pragma once

#include "Window.h"
#include "EditorTitleBar.h"

#include <functional>
#include <string>
#include <vector>

namespace pugi
{
	class xml_node;
}

// The base of an editor with a toolbar and its own panels.
// It fills the main window from a tab beside the Scene, or floats in a window of its own.
class PanelEditor : public Window
{
public:
	explicit PanelEditor(const char* title);

	void Update() override;
	bool Backdrop() const override { return docked; }
	void ResetLayout() override { layoutReset = true; }

	virtual std::string TabName() const { return name; }
	// Gets ready to open from a menu. Returns false when there is nothing to show.
	virtual bool Reopen() { return true; }
	virtual void Close() { enabled = false; }
	virtual void LoadSettings(const pugi::xml_node& settings);
	virtual void SaveSettings(pugi::xml_node settings) const;

	bool Docked() const { return docked; }
	void Dock();
	// Leaves the tab strip. A dragged editor keeps following the mouse.
	void Float(ImVec2 position, bool dragged);
	bool Dragged() const;
	bool DroppedOn(const ImRect& strip);
	// True for the window of this editor and everything inside it.
	bool Owns(const ImGuiWindow* window) const;

	// The space in the main window that the docked panels, Ember Chat and the Library leave.
	ImRect area;
	std::function<void()> selectTab;

protected:
	void AddPanel(const char* title, std::function<void()> draw, ImGuiWindowFlags flags = 0);
	void RevealPanel(const char* title);
	void DockPanel(const char* title, ImGuiID node) const;
	virtual void BuildLayout(ImGuiID root) = 0;
	// The buttons of the toolbar.
	virtual void DrawTools() = 0;
	// Runs before the panels, also while the editor is clipped.
	virtual void BeginFrame() {}
	// Receives actions from all panels while the editor still owns the viewport.
	virtual void DrawDialogs() {}

private:
	struct Panel
	{
		const char* title;
		std::string window;
		std::function<void()> draw;
		ImGuiWindowFlags flags;
		bool open = true;
		bool focus = false;
		// The dock node that the panel moves to the next time it draws.
		ImGuiID dockTo = 0;
		AddMenu menu;
	};

	bool BeginFloating();
	void DrawHeader();
	void DrawToolbar();
	void DrawEditorOptions();
	void DrawDockSpace();
	void DrawPanels();
	void DrawPanelMenu(Panel& panel);
	// Closed panels that can be reopened in this dock node.
	AddMenu::Entries Addable(const ImGuiDockNode& node);
	std::string PanelName(const char* title) const;

	std::vector<Panel> panels;
	ImGuiWindowClass panelClass;
	bool layoutReset = false;

	EditorTitleBar titleBar{EditorTitleBar::Host::Dockable};
	bool docked = true;
	ImVec2 floatingSize{1280, 760};
	ImVec2 floatingPos;
	bool moveToMouse = false, followMouse = false;
};
