#pragma once
#include "Component.h"
#include "Resource.h"
#include <functional>
#include <memory>
#include <map>
#include <optional>

class ComponentUI final : public Component
{
public:
	ComponentUI(GameObject* node, CO_TYPE kind, std::string id);
	nlohmann::ordered_json properties;
	nlohmann::ordered_json sounds = nlohmann::ordered_json::object();
	nlohmann::ordered_json overrides = nlohmann::ordered_json::object();
	std::optional<std::array<float, 6>> pointerRay;
	int pooledIndex = -1;
	std::string pooledTemplate;
	std::vector<std::pair<std::array<float, 4>, std::string>> links;
	std::map<std::string, std::string> inherited;

protected:
	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
};

namespace UI
{
	using Json = nlohmann::ordered_json;
	bool IsType(int type);
	CO_TYPE Type(std::string_view name);
	Json Defaults(CO_TYPE type);
	void Assign(Json& fields, const Json& patch);
	// The type of asset whose ID the field holds, or UNKNOWN when it does not hold an asset.
	RESOURCE_TYPE AssetType(CO_TYPE type, const std::string& key);
	// Visits the fields of a saved component that hold the UUID of a GameObject.
	void ForEachReference(Json& component, const std::function<void(Json&)>& visit);
	ComponentUI* Part(GameObject* node, CO_TYPE type, bool includeDisabled = false);
	GameObject* CanvasOf(GameObject* node);
	ComponentUI* Attach(GameObject* node, CO_TYPE type);
	GameObject* Create(GameObject* parent, const std::string& preset);
	const std::vector<std::string>& Presets();
} // namespace UI
