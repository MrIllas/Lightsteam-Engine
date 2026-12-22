#pragma once
#include "ScriptRuntime.h"
#include <memory>

namespace RuntimeObjects {
    using Scripts::Json;
    std::unique_ptr<GameObject> spawn(GameObject* source,const std::string& prefab,const Json& values,Json& entries);
    std::unique_ptr<GameObject> primitive(const std::string& name);
    Json component(GameObject& object,const std::string& op,const std::string& key,const Json& value);
    Json resources(const std::string& op,const std::string& id);
}
