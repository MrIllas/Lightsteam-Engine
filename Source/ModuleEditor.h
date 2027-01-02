#ifndef __ModuleEditor_H__
#define __ModuleEditor_H__

#include "Module.h"
#include "AddMenu.h"
#include "EditorTheme.h"
#include "EditorHierarchy.h"
#include "InspectorReference.h"
#include "LibraryImport.h"
#include "LibraryThumbnails.h"
#include "PrefabEditor.h"
#include "NewScript.h"
#include "PanelMaximizer.h"
#include "EditorLayouts.h"
#include "EditorStatusBar.h"
#include "EditorTabs.h"
#include "EditorTitleBar.h"
#include "InspectorAnimator.h"
#include "EditorWorkspace.h"
#include "EditorOverlays.h"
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
class AnimationEditor;
class WindowConsole;
class WindowAIChat;
class WindowEmberGameplay;
class WindowDocs;
class WindowVault;
class WindowAudioMixer;
class ProjectHistory;
class WindowCodeEditor;
class WindowProjectSettings;
class AssetEditor;
class Camera;
class ModuleAI;

struct EditorProperties
{
public:
	COLORMODE colorMode = EditorTheme::Default;
	EditorHierarchy hierarchy;
	Inspector::ReferencePick referencePick;
	Inspector::ObjectPicker objectPicker;
	PrefabEditor::Session prefabs;
	NewScript newScript;
	BakedLightingEditor::ProbeCapture reflectionCapture;
	Inspector::AnimatorSection animatorSection;
	std::function<void()> openLighting;
	std::function<void()> openPostProcessing;
	// Opens a clip of a model or an .lsanim file. The character is the object that plays it, if any.
	std::function<void(const std::string& asset, const std::string& clip, GameObject* character)> openClip;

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
	// The room that Ember Chat takes on the right and the Library at the bottom.
	ImVec2 DrawerInset() const;
	void AddEditor(PanelEditor& editor);
	enum class CloseItemKind
	{
		Scene,
		Prefab,
		AssetEditor,
		Code
	};
	struct CloseItem
	{
		CloseItemKind kind;
		std::string key;
		std::string label;
		AssetEditor* editor = nullptr;
		bool checked = true;
	};
	std::vector<CloseItem> closeItems;
	bool closeAwaitingSceneSave = false;
	bool closeAccepted = false;
	std::string closeError;
	bool CanQuit();
	void CollectCloseItems();
	bool SaveCloseItem(CloseItem& item, std::string& error, bool& deferredScene);
	void SaveClosePrompt();
	void DiscardCloseItem(const CloseItem& item);
	void DiscardClosePrompt();
	void CloseSceneSaveFinished(bool saved, const std::string& error);
	void AcceptClose();
	void DrawClosePrompt();
	// The space that a running Game has, including while its view is closed.
	ImVec2 GameRoom() const;
	// A separator divides the groups of a menu.
	struct WindowMenu
	{
		const char* title;
		std::vector<std::vector<const char*>> groups;
	};
	static const std::vector<WindowMenu>& WindowMenus();
	Window* PanelByTitle(std::string_view title) const;
	// The panels that the + in the tab bar of a window offers.
	AddMenu::Entries Addable(const Window& host);
	// Opens the window or brings it to the front. Never closes it.
	void OpenPanel(Window& window);
	WindowAIChat* ember = nullptr;
	WindowEmberGameplay* gameplay = nullptr;
	WindowDocs* docs = nullptr;
	WindowVault* vaultWindow = nullptr;
	WindowAudioMixer* audioMixer = nullptr;
	ProjectHistory* history = nullptr;

	void MainMenuBar();
	// Play controls, or those of the open prefab, and what Ember is doing. Stays below the menu.
	void Toolbar();
	void PlaybackControls();
	bool PlaybackButton(const char* label, const char* shortcut, float side, ImVec4 emberColor);
	void Shortcuts();
	// Escape goes to the drawer in focus, or closes the last one that had the focus.
	void StepBack(bool busy);
	void DrawContext(const ImRect& room);
	void SyncPlayback();
	void SwitchCamera();
	void ToggleTools();
	void TogglePanel(Window& window);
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
	EditorWorkspace workspace{windows};
	EditorOverlays overlays;
	EditorStatusBar statusBar;
	EditorTitleBar titleBar;
	EditorTabs tabs;
	PanelEditor* lastFront = nullptr;
	AnimationEditor* animation = nullptr;
	WindowScene* sceneView = nullptr;
	WindowGame* gameView = nullptr;
	WindowLibrary* drawer = nullptr;
	Window* lastDrawer = nullptr;
	WindowConsole* console = nullptr;
	bool dismissing = false;
	bool popupOpen = false;
	bool inspecting = false;
	bool visitedLive = false;
	bool focusView = true;
	bool wasPlaying = false;
	std::unique_ptr<Camera> editCamera;

	EditorProperties* eProps = nullptr;
};

#endif // __ModuleEditor_H__
