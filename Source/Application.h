#ifndef __APPLICATION_H__
#define __APPLICATION_H__

#include "Globals.h"
#include <SDL3/SDL.h>
#include <functional>
#include <vector>

#define CONFIG_FILENAME "Resources/config.xml"

struct GameConfig;
class Module;
class ModuleNativeWindow;
class ModuleInput;
class ModuleFileSystem;
class ModuleResources;
class ModuleCamera3D;
class ModuleEditor;
class ModuleUI;
class ModuleAudio;
class ModuleScene;

class ModuleRenderer3D;

struct Time
{
	static constexpr int maxFrameCap = 240;
	int frameCap = 60;
	bool capEnabled = true;
	float frameTime = 1.0f / frameCap;
	float deltaTime = 0;

	Time();

	static Time* Instance();

	static void Delete();

	float GetActiveDeltaTime();

private:
	static Time* gTime;
};

class Application
{
public:
	ModuleNativeWindow* nativeWindow = nullptr;
	ModuleInput* input = nullptr;
	ModuleFileSystem* fileSystem = nullptr;
	ModuleResources* resources = nullptr;
	ModuleCamera3D* camera = nullptr;
	ModuleUI* ui = nullptr;
	ModuleAudio* audio = nullptr;
	ModuleScene* scene = nullptr;
	ModuleEditor* editor = nullptr;
	ModuleRenderer3D* renderer3D = nullptr;

	float fps = 1.0f / 60.0f;

private:
	Uint64 frameStart = 0;
	Uint64 deadline = 0;
	int previousLimit = 0;
	std::vector<Module*> modules;

	bool isStopping = false;
	bool offscreen = false;
	int initialized = 0;
	bool running = false, cleaned = false, persist = false;

	Time* gTime = nullptr;

public:
	using EditorFactory = ModuleEditor* (*)(Application*);
	using ModuleFactory = Module* (*)(Application*);
	explicit Application(EditorFactory makeEditor, const GameConfig* game = nullptr, ModuleFactory editorModule = nullptr);
	const GameConfig* const game;
	~Application();

	bool Init(bool offscreen = false);
	bool Offscreen() const;
	UpdateStatus Step(bool tick);
	UpdateStatus Update();
	bool CleanUp();
	bool SaveOnExit() const;

	void StopEngine();
	std::function<bool()> canQuit;

	static Application* Instance();

private:
	void AddModule(Module* mod);
	UpdateStatus RunFrame();
	void FinishUpdate();

	void SaveEditorConfiguration();
	void LoadEditorConfiguration();
};

#endif // !__APPLICATION_H__
