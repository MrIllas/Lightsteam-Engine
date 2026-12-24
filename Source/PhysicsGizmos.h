#pragma once

class GameObject;
class SceneSettings;

// Outlines of physics components in the Scene window.
namespace PhysicsGizmos
{
	void DrawColliders(GameObject* object, const SceneSettings& settings, float opacity);
	void DrawJoints(GameObject* object, const SceneSettings& settings, float opacity);
}
