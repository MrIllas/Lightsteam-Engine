#pragma once
#include "Module.h"
#include "AudioTypes.h"
#include <memory>

struct GameConfig;
namespace Audio
{
	struct Session;
}

class ModuleAudio final : public Module
{
public:
	explicit ModuleAudio(Application* app);
	~ModuleAudio() override;
	bool CleanUp() override;
	UpdateStatus Update() override;
	void Begin(const GameConfig& game, bool silent = false);
	void Leave();
	void Stop();
	void Frame(float dt, bool tick = false);
	void Pause(bool value);
	Audio::Json Command(GameObject* owner, const std::string& action, const Audio::Json& args);
	Audio::Json Stats() const;
	Audio::Json Mixer() const;
	void SetMixer(const Audio::Json& settings);
	void Preview(const GameConfig& settings, bool scene);
	void Audition(const ResourceAudioClip& clip, float volume, bool loop, float time);
	void Cue(const std::string& clip, const std::string& group);
	void Render(float* samples, unsigned frames);
	bool scenePreview = false;
	bool preview = false;

private:
	std::unique_ptr<Audio::Session> session;
};
