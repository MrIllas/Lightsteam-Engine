#pragma once

class GameObject;

// Outlines of physics components in the Scene window.
namespace PhysicsGizmos
{
	void DrawColliders(GameObject* object);
	void DrawJoints(GameObject* object);
}
