#pragma once
#include "Ember.h"

class ResourceMaterial;
class ComponentMeshRenderer;

// Lets Ember read shader properties and edit material assets.
// Assets are named by project path or resource ID.
namespace EmberMaterials
{
	using Json = nlohmann::json;
	// Every shader, or the properties, defaults and compile errors of one.
	Json DescribeShader(const Json& args);
	// Accepts a shader name, path or ID. Returns its ID.
	std::string FindShader(const std::string& name);
	ResourceMaterial& FindMaterial(const std::string& name);
	// Applies every requested change and saves the asset, or changes nothing.
	Json Edit(ResourceMaterial& asset, const Json& args, ComponentMeshRenderer* renderer = nullptr);
	// The file content for a new material.
	std::string Create(const std::string& name, const Json& args);
}
