#pragma once
#include "WindowSettings.h"
#include "EmberSkillUI.h"
#include "GameBuilder.h"
class ModuleScene;
class Application;

class WindowProjectSettings : public WindowSettings
{
	friend class ProjectHistory;
	friend void HistoryKeyboardTest(Application&, int);
	friend struct EmberEditor;
	friend struct EmberCapture;
	friend class WindowAudioMixer;
	friend class ModuleEditor;

public:
	explicit WindowProjectSettings(ModuleScene& scene);
	const char* SettingsKey() const override { return "ProjectSettings"; }
	void FileMenu();
	void Shortcuts();
	void Dialogs();
	void SavePending();

private:
	ModuleScene& scene;
	Ember::ProjectInstructions instructions;
	GameBuilder::Settings settings;
	bool failed = false, loaded = false, dirty = false, saveFailed = false;
	ImGuiID pendingInput = 0;
	int selectedScene = -1;
	std::string status, dialog, sceneError;
	std::filesystem::path lastBuild;
	void DrawGameTime();
	void DrawWorldSpeed();
	void DrawWorldTime();
	void Load();
	bool DrawStatus() override;
	bool PageEnabled(const Category& page) const override { return loaded || (page.group && strcmp(page.group, "Ember") == 0); }
	void DrawText(std::string& value, const char* picker = nullptr);
	void DrawScenes();
	void DrawResources();
	void DrawCollisionMatrix();
	void DrawBuild();
	void Build(bool run);
	void Report(std::string message, bool error);
	void AddScene(const std::string& path);
	void SaveCurrent();
	void Choose(const std::string& action);
	void HandleDialog();
};
