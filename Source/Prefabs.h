#pragma once
#include "Nlohmann/json.hpp"
#include <functional>
#include <map>
class GameObject;

namespace Prefabs
{
	using Json = nlohmann::ordered_json;
	using Reader = std::function<Json(const std::string&)>;
	using Ids = std::map<std::string, std::string>;

	Json Load(const std::string& id);
	Json Read(const std::string& id);
	Json Resolve(const std::string& id, const Reader& reader = Read);
	void Validate(const Json& rows);
	void Refresh(Json& scene, bool strict, const Reader& reader = Read);
	void StripLinks(Json& rows);
	void RemapLink(Json& row, const Ids& ids);
	void Detach(GameObject* object, GameObject* newParent);

	Json CreateInstance(const std::string& id, const Json& source, const std::string& parent);
	Json SourceFor(Json& local);
	Json Baseline(const Json& root);
	Json Subtree(const Json& rows, const std::string& root);
	void Replace(Json& rows, const std::string& root, const Json& replacement);
	Json Properties(Json rows);
	Json Hierarchy(Json properties, const std::string& root);
}
