#pragma once
#include "AudioTypes.h"
#include "Window.h"

class ModuleAudio;
class WindowProjectSettings;
struct GameConfig;

namespace AudioEditor
{
	using Json = Audio::Json;
	ModuleAudio& Engine();
	bool Pick(const char* label, Json& value, RESOURCE_TYPE type = RESOURCE_TYPE::AUDIO_CLIP);
	// Asks for one clip to add. Returns its ID once.
	std::string PickNew(const char* label);
	void Fields(CO_TYPE type, Json& item, GameObject* owner);
	void Asset(ModuleAudio& audio, Resource& asset, bool writable, bool vault = false);
	void FinishPreview(ModuleAudio& audio);
	void StoreFinishedEdit();
	void ToggleScenePreview();
	void Drop(GameObject* target, const char* id, const float* position = nullptr);
	bool Settings(GameConfig& game);
	void Diagnostics();
	void Effects(Json& effects);
	void Number(Json& data, const char* key, const char* label, float min, float max, float speed = .01f);
	void Choice(Json& data, const char* key, const char* label, std::initializer_list<const char*> choices);
	void Toggle(Json& data, const char* key, const char* label);
}

class WindowAudioMixer final : public Window
{
public:
	explicit WindowAudioMixer(WindowProjectSettings& project);
	const char* SettingsKey() const override;
	void Update() override;
	void Sync();

private:
	WindowProjectSettings& project;
	std::string selected = "Master", snapshot, message;
	Audio::Json kept;
	bool keep = false;
	float duration = .5f;
	int easing = 1;
	void Draw(Audio::Json& data, bool playing);
	void AddGroup(Audio::Json& groups);
	void Strip(Audio::Json& groups, Audio::Json& group, const Audio::Json& meters, float height);
	void Inspector(Audio::Json& groups);
	void Snapshots(Audio::Json& snapshots, Audio::Json& groups, bool playing);
};
