#pragma once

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
	void BeforeFrame();
	bool SavedOpen(const Window& panel) const;
	static void Place(const Window& panel);
	void AlignWindows() const;
	void DrawShadows() const;

private:
	using Panels = std::set<std::string>;
	Panels Visible() const;
	void Apply(const Panels& panels);

	const std::vector<Window*>& windows;
	Panels hidden, editing, playTools;
	std::string editLayout;
	const char* iniFilename = nullptr;
	bool playing = false;
};
