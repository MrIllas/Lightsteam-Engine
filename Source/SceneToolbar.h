#pragma once

#include "SceneSettings.h"
#include "Tools/ImGuiUtilities.h"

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
	bool Draw(SceneSettings& settings, SceneProperties& scene, Renderer& renderer, UIEditor::SceneTool& canvas, SceneFind& find, bool input);
	bool openSnaps = false;

private:
	enum class Section
	{
		Canvas,
		Mode,
		Effects,
		Grid,
		Gizmos,
		Audio,
		Transform,
		Handles,
		Snap,
		Rect
	};
	struct Group
	{
		Section section;
		const char* name;
		int buttons;
		const char* labels[3] = {};
		bool expanded = false;
		float Measure(bool withLabels) const;
	};
	static void DrawPill(const ImRect& area);
	static int FitGroups(Group* groups, int count, float available, float& centerGap);
	void DrawGroup(
		const Group& group, bool expanded, SceneSettings& settings, SceneProperties& scene, Renderer& renderer, UIEditor::SceneTool& canvas);
	void Grid(SceneSettings& settings, SceneProperties& scene);
	void Snaps(Gizmos::SnapSettings& snaps);
	void Layers(SceneSettings& settings);
	// Chooses which effects of the scene its view shows. The asset and the Game stay the same.
	void Effects(SceneSettings& settings, const GameObject& root);
	ImGuiTextFilter filter;
};
