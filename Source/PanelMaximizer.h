#pragma once
#include "ImGuiUtilities.h"

#include <utility>
#include <vector>

class Window;

// Expands one editor panel over its whole layout and restores that layout afterwards.
// Panels sharing the layout are hidden. Their dock nodes, tabs and state stay in memory.
class PanelMaximizer
{
public:
	explicit PanelMaximizer(const std::vector<Window*>& windows);

	// Call before and after updating the panels.
	void BeginPanels();
	void EndPanels();

	void PlayStarted(Window& game);
	void Restore();
	void Reset();
	// Clears references before a window is removed from the panel list.
	void Forget(Window& closed);

	const Window* Maximized() const { return panel; }

private:
	bool Maximize(Window& target);
	void MaximizeFloating(ImGuiDockNode& root, const ImGuiWindow& window);
	void RestoreTabs();

	Window* ToggledPanel() const;
	Window* HoveredPanel() const;
	bool LayoutChanged() const;
	bool Dragged() const;

	const std::vector<Window*>& windows;
	Window* panel = nullptr;
	Window* requested = nullptr;
	Window* afterPlay = nullptr;

	// Layout values that change while the panel is maximized.
	ImGuiID rootId = 0;
	ImGuiID centralId = 0;
	ImVec2 windowPos, windowSize;
	ImVec2 rootPos, rootSize;
	short dockOrder = -1;
	std::vector<std::pair<ImGuiWindow*, short>> tabOrder;
};
