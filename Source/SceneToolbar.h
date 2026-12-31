#pragma once

#include "SceneSettings.h"
#include "ImGuiUtilities.h"

struct SceneProperties;
class SceneFind;
class Renderer;
namespace UIEditor
{
	class SceneTool;
}

class SceneToolbar
{
public:
	static float Height();
	// The end of the toolbar row, for a tool that also stays over the running Game.
	static ImRect Slot(ImVec2 corner, float width);
	static void DrawPill(const ImRect& area);
	// Reserve keeps room for the slot. Zero leaves the whole row to the toolbar.
	bool Draw(SceneSettings& settings, SceneProperties& scene, Renderer& renderer, UIEditor::SceneTool& canvas,
		SceneFind& find, bool input, float reserve);
	bool openSnaps = false;

private:
	enum class Section { Canvas, Mode, Effects, Grid, Gizmos, Audio, Transform, Handles, Snap, Rect };
	struct Group
	{
		Section section;
		const char* name;
		int buttons;
		const char* labels[3] = {};
		bool expanded = false;
		float Measure(bool withLabels) const;
	};
	static int FitGroups(Group* groups, int count, float available, float& centerGap);
	void DrawGroup(const Group& group, bool expanded, SceneSettings& settings, SceneProperties& scene,
		Renderer& renderer, UIEditor::SceneTool& canvas);
	void Grid(SceneSettings& settings, SceneProperties& scene);
	void Snaps(Gizmos::SnapSettings& snaps);
	void Layers(SceneSettings& settings);
	// Chooses which effects of the scene its view shows. The asset and the Game stay the same.
	void Effects(SceneSettings& settings, const GameObject& root);
	ImGuiTextFilter filter;
};
