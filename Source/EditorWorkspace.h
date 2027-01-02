#pragma once

#include "Tools/ImGuiUtilities.h"

#include <set>
#include <string>
#include <vector>

class Window;
class PanelMaximizer;
class SceneFind;

// Only tool visibility belongs to a workspace. Scene and Game are permanent views.
class EditorWorkspace
{
public:
	explicit EditorWorkspace(const std::vector<Window*>& windows);

	void Start();
	void ForgetHidden();
	void Toggle(PanelMaximizer& maximizer, SceneFind* find = nullptr);
	void SetPlaying(bool playing, PanelMaximizer& maximizer);
	// An asset editor covers the Scene. Each of the two keeps its own open tools.
	void SetCovered(bool covered, PanelMaximizer& maximizer);
	void BeforeFrame();
	bool SavedOpen(const Window& panel) const;
	static void Place(const Window& panel);

	// Lets panels dock around the Scene, which nothing can cover or move. Draw it before the views and the panels.
	// The inset is the room that Ember Chat takes on the right and the Library at the bottom.
	void DrawDockSpace(ImVec2 inset);
	// The space left for the Scene, the Game or an asset editor.
	const ImRect& ViewArea() const;
	// True for a panel beside the Scene, also while it is closed.
	static bool Docked(const Window& panel);
	// Docks the Hierarchy and the Inspector as in a new project. Call it only between frames.
	void ResetDocking();

	void AlignWindows() const;
	void DrawShadows() const;

private:
	using Panels = std::set<std::string>;
	Panels Visible() const;
	void Apply(const Panels& panels);
	// The Hierarchy above the Inspector, on the left of the Scene.
	void BuildDefaultDocking(ImVec2 size) const;

	const std::vector<Window*>& windows;
	ImRect viewArea;
	Panels hidden, editing, playTools;
	// The tools of the view that is not in front.
	Panels behind, hiddenBehind;
	bool covered = false;
	std::string editLayout;
	const char* iniFilename = nullptr;
	bool playing = false;
	bool defaultDocking = false;
};
