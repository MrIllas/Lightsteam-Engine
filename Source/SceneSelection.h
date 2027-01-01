#pragma once

#include "Tools/ImGuiUtilities.h"
#include <string>
#include <vector>

class GameObject;
class SceneGizmos;
struct VisualPick;

class SceneSelection
{
public:
	enum class Action
	{
		Select,
		Inspect,
		Context
	};

	void Poll(VisualPick& picking, uint64_t generation);
	static ImRect MeshBounds(GameObject& object);
	static void References(SceneGizmos& gizmos, GameObject* icon, bool hovered);
	void Draw(VisualPick& picking, SceneGizmos& gizmos, GameObject* icon, ImVec2 origin, ImVec2 size, bool hovered);
	bool Pressed() const;
	Action TakeAction();

private:
	enum class Mode
	{
		Replace,
		Add,
		Toggle
	};
	void Apply(std::vector<std::string>& hits);
	uint64_t scene = 0, revision = 0;
	int lastFrame = 0;
	ImVec2 start;
	Mode mode = Mode::Replace;
	Action requested = Action::Select, completed = Action::Select;
	bool pressed = false, box = false;
	bool contextClick = false;
	bool pressedCluster = false;
	std::string pressedIcon;
	std::vector<std::string> icons;
};
