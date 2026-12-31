#ifndef __ModuleEditor_H__
#define __ModuleEditor_H__

#include "Module.h"
#include "EditorTheme.h"
#include "EditorHierarchy.h"
#include "InspectorReference.h"
#include "LibraryImport.h"
#include "LibraryThumbnails.h"
#include "NewScript.h"
#include "PanelMaximizer.h"
#include "EditorLayouts.h"
#include "CommandPalette.h"
#include "BakedLightingEditor.h"

#include <filesystem>
#include <iostream>
#include <memory>
#include <vector>
#include <unordered_map>
#include <string_view>
#include <cstdint>

class Application;
namespace Ember
{
	struct Executor;
	class TrialHost;
}

class Window;
class WindowHierarchy;
class WindowScene;
class SceneFind;
class WindowGame;
class WindowLibrary;
class WindowConsole;
class WindowAIChat;
class WindowDocs;
class WindowVault;
class WindowAudioMixer;
class ProjectHistory;
class WindowCodeEditor;
class WindowProjectSettings;
class Camera;
class ModuleAI;


struct EditorProperties
{
public:
	COLORMODE colorMode = EditorTheme::Default;
	EditorHierarchy hierarchy;
	Inspector::ReferencePick referencePick;
	Inspector::ObjectPicker objectPicker;
	NewScript newScript;
	BakedLightingEditor::ProbeCapture reflectionCapture;
	std::function<void()> openLighting;
	std::function<void()> openPostProcessing;

	static EditorProperties* Instance();

	static void Delete();

	void SwitchColorMode();

	WindowCodeEditor* codeEditor = nullptr;

private:
	static EditorProperties* instance;
};

class ModuleEditor : public Module
{
	friend struct EmberEditor;
	friend struct EmberCapture;
	void ConnectCapture(Ember::Executor&);
	void ConnectBackground(Ember::Executor&);
	struct Perspective
	{
		std::string selected;
		bool errors = true, warnings = true, successes = true, engine = true;
		std::shared_ptr<Camera> camera;
		std::unordered_map<std::string, size_t> objects;
	};
	std::unordered_map<int, Perspective> perspectives;
	friend class CommandPalette;
	friend class Ember::TrialHost;
	void ConnectEmber();

public:
	ModuleEditor(Application* app, bool startEnabled = true);

	virtual ~ModuleEditor();

	bool Init();
	bool Start();
	bool CleanUp();

	UpdateStatus PreUpdate() override;
	UpdateStatus Update();
	UpdateStatus PostUpdate();

	void DrawEditorGui();
	bool SceneInputBlocked() const;
	void ShowInspector();
	void ShowHierarchy();
	WindowHierarchy& Hierarchy() const;
	SceneFind& Find() const;

	uint64_t Icon(std::string_view label) const;
	std::unique_ptr<ModuleAI> ai;
	std::filesystem::path vaultDirectory;
	// Editor-hosted windows: other modules can add and remove their own windows.
	void RegisterWindow(Window& window);
	void UnregisterWindow(Window& window);
	WindowAIChat& GetChat() const;
	void OpenDocument(const std::string& path);

private:
	void LoadIcons();
	std::unordered_map<std::string_view, unsigned int> icons;
	std::vector<unsigned int> iconTextures;
	void BeginRender();
	void EndRender();

	void UpdateWindows();
	struct ViewGroup
	{
		const char* title;
		std::vector<const char*> panels;
	};
	static const std::vector<ViewGroup>& ViewGroups();
	Window* PanelByTitle(std::string_view title) const;
	// Opens the window or brings it to the front. Never closes it.
	void OpenPanel(Window& window);
	WindowAIChat* ember = nullptr;
	WindowDocs* docs = nullptr;
	WindowVault* vaultWindow = nullptr;
	WindowAudioMixer* audioMixer = nullptr;
	ProjectHistory* history = nullptr;

	// Size of the toolbar buttons compared to a normal row.
	static constexpr float toolbarScale = 1.5f;
	void MainMenuBar();
	void SubMenuBar();
	void PlaybackControls(float side);
	bool PlaybackButton(const char* name, const char* tooltip, ImVec4 emberColor);
	void Shortcuts();
	// Escape goes back one level in Ember Chat while it has the focus.
	void StepBack(bool busy);
	void SyncPlayback();
	void ToggleFullscreen();
	void StartPlay();
	WindowProjectSettings* projectSettings = nullptr;
	LibraryThumbnails thumbnails;
	LibraryImport imports;

	void SaveSettingsData(pugi::xml_node& save) override;

	void LoadSettingsData(pugi::xml_node& load) override;

private:
	std::vector<Window*> windows;
	PanelMaximizer maximizer{windows};
	EditorLayouts layouts;
	CommandPalette palette;
	WindowScene* sceneView = nullptr;
	WindowGame* gameView = nullptr;
	WindowConsole* console = nullptr;
	bool popupOpen = false;
	bool wasPlaying = false;

	EditorProperties* eProps = nullptr;
};

#endif // __ModuleEditor_H__
