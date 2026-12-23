#pragma once
#include "ScriptRuntime.h"
#include <memory>

namespace RuntimeObjects
{
	using Scripts::Json;
	std::unique_ptr<GameObject> Spawn(GameObject* source, const std::string& prefab, const Json& values, Json& entries);
	std::unique_ptr<GameObject> Primitive(const std::string& name);
	Json ParseComponent(GameObject& object, const std::string& op, const std::string& key, const Json& value);
	Json Resources(const std::string& op, const std::string& id);
}
