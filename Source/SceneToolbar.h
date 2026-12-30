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
	bool Draw(SceneSettings& settings, SceneProperties& scene, Renderer& renderer, UIEditor::SceneTool& canvas,
		SceneFind& find, bool input);
	bool openSnaps = false;

private:
	enum class Section { Canvas, Mode, Grid, Gizmos, Audio, Transform, Handles, Snap, Rect };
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
	ImGuiTextFilter filter;
};
