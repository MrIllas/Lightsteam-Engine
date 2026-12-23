#pragma once
#include "Nlohmann/json.hpp"

class GameObject;

// The physics requests of scripts that are not worth a fast path.
namespace PhysicsCommands
{
	bool Handles(const std::string& op);
	// True when the request can change what the physics world looks like.
	bool Changes(const std::string& op);
	// The owner can be null for requests about the whole scene. Returns false for an unknown request.
	bool Process(const nlohmann::ordered_json& request, nlohmann::ordered_json& result, GameObject* root, GameObject* owner);
}
