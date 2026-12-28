#pragma once

#include "SceneSettings.h"
#include "ImGuiUtilities.h"

struct SceneProperties;

class SceneToolbar
{
public:
	void Draw(SceneSettings& settings, SceneProperties& scene);
	bool openSnaps = false;

private:
	void Group(int index, bool labels, SceneSettings& settings, SceneProperties& scene);
	void Grid(SceneSettings& settings, SceneProperties& scene);
	void Snaps(Gizmos::SnapSettings& snaps);
	void Layers(SceneSettings& settings);
	ImGuiTextFilter filter;
};
