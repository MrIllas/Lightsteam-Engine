#pragma once

class GameObject;
class SceneSettings;

// Outlines of physics components in the Scene window. pixels is the screen size of one world unit at the object.
namespace PhysicsGizmos
{
	void DrawColliders(GameObject* object, const SceneSettings& settings, float opacity, float pixels);
	void DrawJoints(GameObject* object, const SceneSettings& settings, float opacity, float pixels);
}
