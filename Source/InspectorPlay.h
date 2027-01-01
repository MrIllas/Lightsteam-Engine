#pragma once
#include "Authoring.h"
#include "ModuleScene.h"
#include "Component.h"
#include <map>

// The lifetime of this object is exactly one editor Play session. Never put
// retention flags in game objects, components, prefab data or project settings.
class InspectorPlay final : public PlayInspection
{
	using Json = nlohmann::ordered_json;

public:
	InspectorPlay(ModuleScene&, Authoring::Project&);
	static InspectorPlay* Current(ModuleScene& scene);
	const Json& Types() const;
	bool Any() const;
	const std::map<std::string, Authoring::KeepItem>& Items() const;
	bool Captured() const;
	void Remove(const std::string& key);
	void RemoveObject(const std::string& object);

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
	void CaptureScript(const std::string& object, Json& entry, const Json& values);
	void CaptureEntries(GameObject& object, CO_TYPE type, Json& entries, const Json& live, const Json& values);
	void CaptureComponent(GameObject& object, Component& source, Component& current, const Json& values);
	void Skip(const std::string& key, const std::string& reason);
	void SkipObject(const std::string& object, const std::string& reason);
	void Changed(const std::string& key, const Json& before, const Json& after);
	void ApplyComponent(GameObject& object, Json& data);

	ModuleScene& scene;
	Authoring::Project& project;
	Json types;
	bool captured = false;
	std::map<std::string, GameObject*> original;
	std::map<std::string, Authoring::KeepItem> keep;
	std::map<std::string, Json> changes;
};
