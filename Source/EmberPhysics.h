#pragma once
#include "Component.h"
#include "Ember.h"

// Lets Ember add, read, change and remove physics components.
// An object can have several colliders and joints, so those also have an instance ID.
namespace EmberPhysics
{
	using Json = nlohmann::json;
	// Rigidbody, character, or the name of a collider or joint type. Returns NONE for other names.
	CO_TYPE FindType(const std::string& component);
	Json Add(GameObject* object, const std::string& component);
	// Applies every setting in the arguments, or changes nothing. Returns all settings.
	Json Edit(GameObject* object, const Json& args);
	void Remove(GameObject* object, const Json& args);

	// The background worker has no project resources, so the editor sends the meshes that mesh colliders use.
	Json DescribeMeshes(GameObject* root);
	void LoadMeshes(const Json& meshes);
}
