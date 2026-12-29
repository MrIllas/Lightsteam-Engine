#pragma once

#include "Material.h"

#include <unordered_map>

// Scoped to one uninterrupted pass. Draws with overrides still bind their own data.
class PassMaterials
{
public:
	explicit PassMaterials(ShaderPass pass);
	MaterialDraw Prepare(Material& material, const MaterialProperties& properties, MotionInputs* history = nullptr);

private:
	struct Entry
	{
		MaterialDraw draw;
		MotionInputs inputs;
	};

	ShaderPass pass;
	std::unordered_map<Material*, Entry> entries;
};
