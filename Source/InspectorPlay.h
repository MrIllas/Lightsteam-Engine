#pragma once
#include "ModuleScene.h"
#include "Component.h"
#include <map>
#include <set>

namespace Authoring
{
	class Project;
}

// The lifetime of this object is exactly one editor Play session. Never put
// retention flags in game objects, components, prefab data or project settings.
class InspectorPlay final : public PlayInspection
{
	using Json = nlohmann::ordered_json;

public:
	InspectorPlay(ModuleScene&, Authoring::Project&);
	static InspectorPlay* Current(ModuleScene& scene);
	const Json& Types() const
	{
		return types;
	}
	bool Any() const
	{
		return !keep.empty() || !changes.empty();
	}
	enum class State
	{
		Unavailable,
		Off,
		Mixed,
		On
	};
	State Get(GameObject&, CO_TYPE, const std::string& entry = {}) const;
	void Set(GameObject&, CO_TYPE, const std::string& entry, bool enabled);
	void Capture() noexcept override;
	void Apply() noexcept override;

private:
	std::vector<std::string> Keys(GameObject&, CO_TYPE, const std::string&) const;
	ModuleScene& scene;
	Authoring::Project& project;
	Json types;
	bool captured = false;
	std::map<std::string, GameObject*> original;
	std::set<std::string> keep;
	std::map<std::string, Json> changes;
};
