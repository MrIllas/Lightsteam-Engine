#pragma once
#include "Nlohmann/json.hpp"
#include <functional>
#include <map>
class GameObject;

namespace Prefabs {
    using Json = nlohmann::ordered_json;
    using Reader = std::function<Json(const std::string&)>;
    using Ids = std::map<std::string,std::string>;

    Json load(const std::string& id);
    Json read(const std::string& id);
    Json resolve(const std::string& id, const Reader& reader = read);
    void validate(const Json& rows);
    void refresh(Json& scene, bool strict, const Reader& reader = read);
    void stripLinks(Json& rows);
    void remapLink(Json& row, const Ids& ids);
    void detach(GameObject* object, GameObject* newParent);

    Json instance(const std::string& id, const Json& source, const std::string& parent);
    Json sourceFor(Json& local);
    Json baseline(const Json& root);
    Json subtree(const Json& rows, const std::string& root);
    void replace(Json& rows, const std::string& root, const Json& replacement);
    Json properties(Json rows);
    Json hierarchy(Json properties, const std::string& root);
}
