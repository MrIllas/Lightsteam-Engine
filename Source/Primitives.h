#pragma once

class GameObject;

namespace Primitives
{
	struct Shape
	{
		const char* name;
		const char* file;
	};

	inline constexpr Shape shapes[] = {
		{"Cube", "cube.fbx"},
		{"Cylinder", "cylinder.fbx"},
		{"Ico Sphere", "icoSphere.fbx"},
		{"Plane", "plane.fbx"},
		{"Quad", "quad.fbx"},
		{"UV Sphere", "uvSphere.fbx"}
	};
	inline constexpr char folder[] = "Packages/Primitives";
	inline constexpr char material[] = "Default.material";

	GameObject* Place(const Shape& shape, GameObject* parent);
}
