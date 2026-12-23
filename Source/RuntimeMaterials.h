#pragma once
#include "ScriptRuntime.h"

class ComponentMeshRenderer;

// The script side of materials, shaders and global shader values.
namespace RuntimeMaterials
{
	using Scripts::Json;
	// Returns false when the operation belongs to another part of the bridge.
	bool Process(const std::string& op, const std::string& id, const std::string& key, const Json& value, Json& result);
	// Read or assign the material of a renderer. The key is own or shared.
	Json ProcessRenderer(ComponentMeshRenderer& renderer, const std::string& key, const Json& value);
	// Forget script materials and return assets and globals to their saved state.
	void Reset();
}
