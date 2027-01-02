#pragma once
#include "WindowSettings.h"
#include "EmberSkillUI.h"
#include "GameBuilder.h"
class ModuleScene;
class WindowProjectSettings : public WindowSettings
{
	friend class ProjectHistory;
	friend struct EmberEditor;
	friend struct EmberCapture;
	friend class WindowAudioMixer;
	friend class ModuleEditor;
	friend class EditorClosePrompt;
	friend class CommandPalette;

public:
	explicit WindowProjectSettings(ModuleScene& scene);
	const char* SettingsKey() const override;
	void FileMenu();
	void Shortcuts();
	void Dialogs();
	void SavePending();

private:
	ModuleScene& scene;
	Ember::ProjectInstructions instructions;
	GameBuilder::Settings settings;
	bool failed = false, loaded = false, dirty = false, saveFailed = false, chosen = false;
	ImGuiID pendingInput = 0;
	int selectedScene = -1;
	std::string status, dialog, sceneError;
	std::filesystem::path lastBuild;
	std::string profileName;
	std::function<void(bool, const std::string&)> sceneSaveFinished;
	void DrawPipeline();
	void DrawProfiles();
	void DrawProfileActions();
	void DrawProfileSettings();
	void DrawForwardQuality(StandardQuality& quality);
	void DrawRayQuality(RayQuality& rays);
	void DrawPolyxQuality(PolyxQuality& polyx);
	// Shows the choice at once. Writes the file when the user accepts it.
	void ApplyChoice();
	void DrawPostProcessing(std::string& id);
	void DrawGameTime();
	void DrawWorldSpeed();
	void DrawWorldTime();
	void Load(bool startup = false);
	bool DrawStatus() override;
	bool PageEnabled(const Category& page) const override;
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
