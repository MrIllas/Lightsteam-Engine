#pragma once
#include <string>

class GameObject;
class ModuleResources;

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
		{"UV Sphere", "uvSphere.fbx"}};
	inline constexpr char folder[] = "Packages/Primitives";
	inline constexpr char material[] = "Default.material";
	inline constexpr char materialPreview[] = "Packages/MaterialPreview.fbx";

	// The material asset for new meshes, or an empty string before packages exist.
	std::string DefaultMaterial();
	GameObject* Place(const Shape& shape, GameObject* parent);
	GameObject* PlaceEmber(ModuleResources& resources, GameObject* parent);
}
