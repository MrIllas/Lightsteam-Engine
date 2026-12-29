#pragma once

#include "ImGuiUtilities.h"
#include <string>
#include <vector>

class GameObject;
class SceneGizmos;
struct VisualPick;

class SceneSelection
{
public:
	void Poll(VisualPick& picking, uint64_t generation);
	void Draw(VisualPick& picking, const SceneGizmos& gizmos, GameObject* icon,
		ImVec2 origin, ImVec2 size, ImVec2 pixels, bool hovered);
	bool Pressed() const;

private:
	enum class Mode { Replace, Add, Toggle };
	void Apply(std::vector<std::string>& hits);
	uint64_t scene = 0, revision = 0;
	int lastFrame = 0;
	ImVec2 start;
	Mode mode = Mode::Replace;
	bool pressed = false, box = false;
	std::string pressedIcon;
	std::vector<std::string> icons;
};
