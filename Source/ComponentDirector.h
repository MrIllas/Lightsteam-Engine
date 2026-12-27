#pragma once
#include "Animation.h"
#include "Component.h"

class ModuleAudio;

class ComponentDirector final : public Component
{
public:
	using Json = Animation::Json;
	ComponentDirector(GameObject* owner, std::string id);
	void Init() override;
	void UpdateGUI() override;
	Json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
	void Sample(GameObject* root, float previous, float now, ModuleAudio* audio, int depth = 0);
	void Advance(GameObject* root, ModuleAudio& audio);
	static void Step(GameObject* root, ModuleAudio& audio);
	Json Command(const std::string& key, const Json& value);
	Json settings;
	std::vector<Json> events;
	float time = 0;
	bool playing = false;

private:
	void Subtitles(GameObject* root, float now);
};
