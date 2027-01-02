#define IMGUI_DEFINE_MATH_OPERATORS
#include "AudioEditor.h"
#include "ModuleEditor.h"
#include "WindowLighting.h"
#include "WindowPostProcessing.h"
#include "ShaderManager.h"
#include "ModuleAI.h"

#include "Application.h"
#include "ModuleInput.h"
#include "ModuleCamera3D.h"
#include "ModuleRenderer3D.h"
#include "NativeWindow/NativeWindowProperties.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "ModuleScene.h"
#include "MeshImporter.h"
#include "Primitives.h"
#include "TextureImporter.h"

#include "Window.h"
#include "WindowAbout.h"
#include "WindowAIChat.h"
#include "WindowEmberGameplay.h"
#include "WindowDocs.h"
#include "WindowEvolveEmber.h"
#include "WindowConfiguration.h"
#include "WindowProjectSettings.h"
#include "WindowConsole.h"
#include "WindowScene.h"
#include "WindowGame.h"
#include "WindowHierarchy.h"
#include "AnimationEditor.h"
#include "WindowAnimation.h"
#include "GameObject.h"
#include "WindowInspector.h"
#include "WindowLibrary.h"
#include "WindowUsages.h"
#include "WindowVault.h"
#include "WindowCodeEditor.h"

#include "GameTime.h"

#include "ImGui/imgui_impl_sdl3.h"
#include "Graphics.h"
#include "imgui_impl_vulkan.h"
#include "ImGui/imgui_internal.h"
#include "ImGuizmo/ImGuizmo.h"
#include "Gizmos/Gizmos.h"
#include "ProjectHistory.h"
#include "ProjectCreation.h"
#include "ProjectManager.h"
#include "ProjectFolder.h"
#include "PrefabEditor.h"
#include <algorithm>
#include <utility>

namespace
{
	constexpr const char* toolbarName = "##Toolbar";
}

#pragma region EditorProperties
EditorProperties* EditorProperties::Instance()
{
	if (instance == nullptr)
		instance = new EditorProperties();

	return instance;
}

void EditorProperties::Delete()
{
	if (instance != nullptr)
	{
		RELEASE(instance);
	}
}

void EditorProperties::SwitchColorMode()
{
	ImGuiStyle& style = ImGui::GetStyle();
	EditorTheme::Apply(colorMode, style);
	if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
	{
		style.Colors[ImGuiCol_WindowBg].w = 1.0f;
	}
}

EditorProperties* EditorProperties::instance = nullptr;

#pragma endregion Editor Properties Singleton Struct

ModuleEditor::ModuleEditor(Application* app, bool startEnabled) : Module(app, startEnabled)
{
	name = "Editor";
	ai = std::make_unique<ModuleAI>(app);
	eProps = EditorProperties::Instance();
}

ModuleEditor::~ModuleEditor()
{
}

bool ModuleEditor::Init()
{
	MeshImporter::Init();
	ai->Init();
	app->resources->importModel = MeshImporter::ImportToProject;
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	LOG(LOG_TYPE::ENGINE, "INIT: ImGui.")

	// Flags
	ImGuiIO& io = ImGui::GetIO();
	(void)io;
	io.WantCaptureMouse = true;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // Enable Keyboard Controls
	// io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;      // Enable Gamepad Controls
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable; // Enable Docking
	io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable; // Enable Multi-Viewport / Platform Windows

	io.IniFilename = "imgui-workspace.ini";
	ImGuiStyle& style = ImGui::GetStyle();
	style.WindowMenuButtonPosition = ImGuiDir_None;
	style.WindowRounding = 5.f;
	style.WindowTitleAlign = {0.f, .5f};
	for (SDL_Scancode key : {SDL_SCANCODE_F3, SDL_SCANCODE_F5, SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F11})
	{
		app->input->reservedKeys[key] = true;
	}

	return true;
}

void ModuleEditor::LoadIcons()
{
	// Keys are stable ImGui labels. Aliases share the same texture.
	auto load = [this](const char* file, std::initializer_list<std::string_view> labels, bool monochrome = true)
	{
		int handle = TextureImporter::ImportResourceIcon(std::string("Resources/icons/") + file, monochrome);
		if (!handle)
			return;
		iconTextures.push_back(handle);
		for (std::string_view label : labels)
		{
			icons.emplace(label, handle);
		}
	};
	WindowVault::LoadIcons(load);
	load("Logo/logo.png", {"Lightsteam.Logo"}, false);
	load("Windows/window_about.png", {"About"});
	load("Vault/keyframe.png", {"Animation"});
	load("Windows/window_ai.png", {"AI", WindowAIChat::Title, WindowEmberGameplay::Title, WindowEvolveEmber::Title});
	load("Ember/activity.png", {"Ember.Activity"}, false);
	load("Ember/tasks.png", {"Ember.Tasks"}, false);
	load("Ember/information.png", {"Ember.Information"});
	load("Windows/window_code.png", {"Code Editor"});
	load("Windows/window_console.png", {"Console"});
	load("Windows/window_game.png", {"Game"});
	load("Windows/window_hierarchy.png", {"Hierarchy"});
	load("Windows/window_inspector.png", {"Inspector"});
	load("Windows/window_library.png", {"Library"});
	load("Windows/window_settings.png", {"Configuration", "Project Settings"});
	load("Windows/window_animator.png", {"Animator"});
	load("Windows/window_timeline.png", {"Timeline"});
	load("Windows/window_audio_mixer.png", {"Audio Mixer"});
	load("Windows/window_lighting.png", {"Lighting"});
	load("Windows/window_post_processing.png", {"Post-Processing"});
	load("Windows/window_history.png", {"History"});
	load("Windows/window_usages.png", {"Find Usages"});
	load("player-play.png", {"Play", "Resume", "Build and Run"});
	load("player-stop.png", {"Stop"});
	load("player-pause.png", {"Pause"});
	load("player-skip-forward.png", {"Step Frame"});
	load("hammer.png", {"Build", "Build Game", "Build Settings", "Build Settings...", "Compile Scripts"});
	load("bug.png", {"Icon.Bug"});
	load("engine.png", {"Icon.Engine"});
	load("caret-down.png", {"Back"});
	load("Library/icon_csharp.png", {"Library.CSharp"});
	load("Hierarchy/axis-x.png", {"Hierarchy.axis-x"});
	load("Hierarchy/camera.png", {"Hierarchy.camera"});
	load("Hierarchy/bulb.png", {"Hierarchy.bulb"});
	load("Hierarchy/sun.png", {"Hierarchy.sun"});
	load("Hierarchy/hierarchy.png", {"Hierarchy.hierarchy"});
	load("Hierarchy/eye.png", {"Hierarchy.eye"});
	load("Hierarchy/eye-off.png", {"Hierarchy.eye-off"});
	load("Hierarchy/lock.png", {"Hierarchy.lock"});
	load("Hierarchy/lock-open.png", {"Hierarchy.lock-open"});
	load("Hierarchy/filter.png", {"Hierarchy.filter"});
	load("Hierarchy/search.png", {"Hierarchy.search", "Find"});
	load("Hierarchy/chevrons-down.png", {"Hierarchy.chevrons-down"});
	load("Hierarchy/chevrons-up.png", {"Hierarchy.chevrons-up"});
	load("Hierarchy/square-dashed.png", {"Hierarchy.square-dashed"});
	load("Hierarchy/point.png", {"Hierarchy.point"});
	load("Scene/arrows-move.png", {"Scene.arrows-move"});
	load("Scene/rotate.png", {"Scene.rotate"});
	load("Scene/resize.png", {"Scene.resize"});
	load("Scene/focus-centered.png", {"Scene.focus-centered"});
	load("Scene/transform-point.png", {"Scene.transform-point"});
	load("Scene/world.png", {"Scene.world"});
	load("Scene/ruler-measure.png", {"Scene.ruler-measure"});
	load("Scene/angle.png", {"Scene.angle"});
	load("Scene/arrows-diagonal-2.png", {"Scene.arrows-diagonal-2"});
	load("Scene/view-360.png", {"Scene.view-360"});
	load("Scene/sphere.png", {"Scene.sphere"});
	load("Scene/sparkles.png", {"Scene.sparkles"});
	load("Scene/circle-filled.png", {"Scene.circle-filled"});
	load("Scene/3d-cube-sphere.png", {"Scene.3d-cube-sphere"});
	load("Scene/vector-triangle.png", {"Scene.vector-triangle"});
	load("Scene/capsule.png", {"Scene.capsule"});
	load("Scene/link.png", {"Scene.link"});
	load("Scene/weight.png", {"Scene.weight"});
}

uint64_t ModuleEditor::Icon(std::string_view label) const
{
	std::unordered_map<std::string_view, unsigned int>::const_iterator it = icons.find(label);
	return it == icons.end() ? 0 : Graphics::UiTexture(it->second);
}

bool ModuleEditor::Start()
{
	titleBar.Attach(NativeWindowProperties::Instance()->window);
	LoadIcons();
	ImGui::SetLabelIconProvider(this, [](void* data, const char* label) -> ImTextureID
	{
		return static_cast<ModuleEditor*>(data)->Icon(label);
	});

	// Create Windows
	WindowConfiguration* configuration = new WindowConfiguration(*ai);
	windows.emplace_back(configuration);
	projectSettings = new WindowProjectSettings(*app->scene);
	windows.emplace_back(projectSettings);
	SceneProperties* scene = SceneProperties::Instance();
	scene->scenePath = Projects::StartupScene(projectSettings->settings, projectSettings->loaded);
	if (scene->scenePath == "Assets/Scenes/Main.sc")
		Projects::PrepareRenderingShowcase(*app->resources);
	scene->loadSceneRequest = true;
	if (scene->scenePath == "Assets/Scenes/Main.sc")
	{
		ProjectFolder* root = FileSystemProperties::Instance()->rootFolder;
		ProjectManager::FolderSystemUpdate(root, true);
		for (ProjectFolder* folder : root->children)
		{
			if (folder->path == "Assets/Scenes")
				ProjectManager::FolderSystemUpdate(folder);
		}
	}
	projectSettings->instructions.skills = &ai->skills;
	console = new WindowConsole();
	sceneView = new WindowScene(*app, true);
	gameView = new WindowGame(*app);
	windows.emplace_back(console);
	windows.emplace_back(sceneView);
	windows.emplace_back(gameView);
	WindowHierarchy* hierarchy = new WindowHierarchy();
	gameView->revealCamera = [this, hierarchy](GameObject* object)
	{
		hierarchy->Reveal(object);
		OpenPanel(*hierarchy);
	};
	hierarchy->createEmber = [this](GameObject* parent)
	{
		Primitives::PlaceEmber(*app->resources, parent);
	};
	windows.emplace_back(hierarchy);
	WindowLibrary* library = new WindowLibrary(thumbnails);
	drawer = library;
	eProps->objectPicker.library = library;
	eProps->objectPicker.thumbnails = &thumbnails;
	windows.emplace_back(new WindowInspector(projectSettings->settings.game, library));
	windows.emplace_back(library);
	WindowUsages* usages = new WindowUsages();
	windows.emplace_back(usages);
	library->revealLibrary = [this, library]
	{
		OpenPanel(*library);
	};
	library->findUsages = [this, usages](const std::string& path)
	{
		usages->Find(path);
		OpenPanel(*usages);
	};
	usages->revealObject = [this](GameObject* node)
	{
		OpenPanel(*sceneView);
		Find().Reveal(node);
	};
	usages->revealAsset = [this, library](const std::string& path)
	{
		if (!library->RevealFile(path, true))
			return false;
		OpenPanel(*PanelByTitle("Inspector"));
		return true;
	};
	usages->revealSettings = [this]
	{
		OpenPanel(*projectSettings);
	};
	eProps->codeEditor = new WindowCodeEditor(*app);
	AddEditor(*eProps->codeEditor);
	ember = new WindowAIChat(*ai, [configuration]
	{
		configuration->OpenEmber();
	});
	windows.emplace_back(ember);
	gameplay = new WindowEmberGameplay(*ember);
	windows.emplace_back(gameplay);
	ember->hasGameplay = [this](int id)
	{
		return gameplay->HasTest(id);
	};
	ember->watchGameplay = [this](int id)
	{
		OpenPanel(*gameplay);
		gameplay->Watch(id);
	};
	vaultWindow = new WindowVault(*ai, *app->audio, &ember->Vault());
	vaultWindow->directory = vaultDirectory;
	vaultWindow->scenePreviews = &thumbnails.scenes;
	AddEditor(*vaultWindow);
	audioMixer = new WindowAudioMixer(*projectSettings);
	windows.emplace_back(audioMixer);
	WindowLighting* lighting = new WindowLighting(*app->scene);
	windows.emplace_back(lighting);
	eProps->openLighting = [this, lighting]
	{
		OpenPanel(*lighting);
	};
	WindowPostProcessing* postProcessing = new WindowPostProcessing(*app->scene);
	windows.emplace_back(postProcessing);
	eProps->openPostProcessing = [this, postProcessing]
	{
		OpenPanel(*postProcessing);
	};
	animation = new AnimationEditor(*app->camera, *app->resources);
	AddEditor(*animation);
	eProps->openClip = [this](const std::string& asset, const std::string& clip, GameObject* character)
	{
		if (wasPlaying)
			return;
		const std::string id = character ? character->uuid : std::string();
		if (animation->Show(asset, clip, id))
		{
			OpenPanel(*animation);
			return;
		}
		animation->Settle([this, asset, clip, id]
		{
			if (animation->Open(asset, clip, id))
				OpenPanel(*animation);
		});
	};
	animation->revealAsset = [this, library](const std::string& path)
	{
		if (library->RevealFile(path))
			OpenPanel(*library);
	};
	for (const char* title : {"Animator", "Timeline"})
		windows.emplace_back(new WindowAnimation(title));
	vaultWindow->revealVault = [this]
	{
		OpenPanel(*vaultWindow);
	};
	library->showLicense = [this](const std::string& path, const std::string& id)
	{
		vaultWindow->ProjectLicense(path, id);
	};
	library->importVault = [this](const std::string& path)
	{
		OpenPanel(*vaultWindow);
		vaultWindow->ImportInto(path);
	};
	docs = new WindowDocs();
	windows.emplace_back(docs);
	ember->chatSession.manual = &docs->manual;
	ember->openDocs = [this](const std::string& target)
	{
		docs->Open(target);
	};
	docs->quote = [this](const std::string& text)
	{
		ember->enabled = ember->focus = true;
		ember->browser.visible = false;
		ember->chatSession.Quote(text);
		if (ImGui::FindWindowByName(WindowAIChat::Title))
			ImGui::SetWindowFocus(WindowAIChat::Title);
	};
	windows.emplace_back(new WindowAbout());
	history = new ProjectHistory(*app, *static_cast<WindowLibrary*>(PanelByTitle("Library")), *eProps->codeEditor, *projectSettings);
	eProps->objectPicker.record = [this]
	{
		history->CaptureEdit();
	};
	windows.emplace_back(history);
	for (Window* window : windows)
		window->addable = [this](const Window& host)
		{
			return Addable(host);
		};
	ember->drawHistory = [this](const Ember::Conversation& chat)
	{
		history->DrawChatHistoryMenu(chat);
	};
	ember->sceneDirty = [this]
	{
		return history->Dirty();
	};
	hierarchy->sceneDirty = ember->sceneDirty;
	ember->saveScene = [this]
	{
		history->SaveCurrent();
	};
	app->scene->beforeSave = [this](const std::string& path)
	{
		history->CheckSave(path);
	};
	app->scene->afterSave = [this](const std::string& path)
	{
		history->Saved(path);
		thumbnails.scenes.Project(path, true);
	};
	app->fileSystem->onDrop = [this](const std::string& path, const std::string& folder)
	{
		imports.Drop(path, folder);
	};
	ConnectEmber();
	history->ConnectEmber(*ember);
	app->input->chatDrop = [this](const char* path, float x, float y)
	{
		return vaultWindow->Drop(path, x, y) || ember->Drop(path, x, y);
	};

	// START Standard windows
	for (int i = 0; i < windows.size(); ++i)
	{
		windows[i]->Start();
	}

	app->canQuit = [this]
	{
		return CanQuit();
	};
	layouts.Load();
	Graphics::InitUI();

	return true;
}

bool ModuleEditor::CleanUp()
{
	titleBar.Detach();
	if (app->SaveOnExit() && projectSettings)
		projectSettings->SavePending();
	app->input->chatDrop = {};
	app->fileSystem->onDrop = {};
	app->renderer3D->afterPresent = {};
	if (ember && ember->chatSession.editor.cancelCapture)
		ember->chatSession.editor.cancelCapture(0);
	if (vaultWindow)
		vaultWindow->Shutdown();
	if (ember)
		ember->Shutdown();
	if (gameplay)
		gameplay->Clear();
	eProps->hierarchy.Close();
	eProps->reflectionCapture.Reset();
	ai->CleanUp();
	Gizmos::Shutdown();
	MeshImporter::CleanUp();
	app->canQuit = nullptr;
	if (ImGuiContext* context = ImGui::GetCurrentContext())
	{
		ImGui::SetLabelIconProvider(nullptr, nullptr);
		maximizer.Restore();
		workspace.SetPlaying(false, maximizer);
		workspace.BeforeFrame();
		if (!app->SaveOnExit())
			context->IO.IniFilename = nullptr;
	}
	for (unsigned int handle : iconTextures)
	{
		Graphics::Destroy(handle);
	}
	iconTextures.clear();
	icons.clear();
	EmberTranscript::ClearImages();
	thumbnails.Clear();
	Graphics::ShutdownUI();
	if (ImGui::GetCurrentContext())
		ImGui::DestroyContext();

	// Clean Windows
	for (int i = 0; i < windows.size(); ++i)
	{
		RELEASE(windows[i]);
	}

	eProps->codeEditor = nullptr;

	// Delete Editor Properties
	eProps->Delete();

	return true;
}

UpdateStatus ModuleEditor::PreUpdate()
{
	eProps->reflectionCapture.Finish();
	thumbnails.scenes.Finish();
	// Gameplay steps before the new ImGui frame. Route the initial press using the
	// visible window rectangles so a foreground tool cannot also click the game.
	if (Scripts::gameFocused)
	{
		ModuleInput& input = *app->input;
		if (input.GetKey(SDL_SCANCODE_F3) == KEY_DOWN || input.GetKey(SDL_SCANCODE_F8) == KEY_DOWN ||
			(input.GetKey(SDL_SCANCODE_SPACE) == KEY_DOWN && input.GetGameKey(SDL_SCANCODE_SPACE) == KEY_IDLE))
		{
			Scripts::gameFocused = false;
		}
		if (input.GetMouseButton(SDL_BUTTON_LEFT) == KEY_DOWN || input.GetMouseButton(SDL_BUTTON_RIGHT) == KEY_DOWN ||
			input.GetMouseButton(SDL_BUTTON_MIDDLE) == KEY_DOWN || input.GetMouseZ())
		{
			if (SDL_GetMouseFocus() != NativeWindowProperties::Instance()->window)
				Scripts::gameFocused = false;
			ImVec2 mouse;
			SDL_GetGlobalMouseState(&mouse.x, &mouse.y);
			if (const ImGuiWindow* window = ImGui::WindowAt(mouse, ImGui::GetMainViewport()))
			{
				if (window->RootWindow->ID != ImHashStr("Game"))
					Scripts::gameFocused = false;
			}
		}
	}
	return UPDATE_CONTINUE;
}

UpdateStatus ModuleEditor::Update()
{
	ShaderManager::RefreshIncludes();
	eProps->hierarchy.Sync(app->scene->Authored());
	ai->Update();
	vaultWindow->Poll();
	DrawEditorGui();
	gameplay->FinishFrame();
	thumbnails.scenes.Record();
	thumbnails.models.Record();

	return UPDATE_CONTINUE;
}

void ModuleEditor::RegisterWindow(Window& window)
{
	windows.emplace_back(&window);
	window.addable = [this](const Window& host)
	{
		return Addable(host);
	};
}

void ModuleEditor::UnregisterWindow(Window& window)
{
	maximizer.Forget(window);
	std::erase(windows, &window);
}

WindowAIChat& ModuleEditor::GetChat() const
{
	return *ember;
}

void ModuleEditor::OpenDocument(const std::string& path)
{
	eProps->codeEditor->OpenDocument(path, true);
}

UpdateStatus ModuleEditor::PostUpdate()
{
	// DrawEditorGui();

	return UPDATE_CONTINUE;
}

void ModuleEditor::DrawEditorGui()
{
	const COLORMODE frameTheme = eProps->colorMode;
	BeginRender();

	// Script builds, disk changes and exit prompts also run with Code Editor hidden.
	history->Begin();
	eProps->codeEditor->PollProject();
	eProps->newScript.Update(*app->scene);
	history->PollEmber();
	SyncPlayback();
	tabs.UpdateFocus(wasPlaying);
	Shortcuts();
	// Checked a frame later, so a panel opened from the menu keeps the focus.
	if (ImGui::TookFocus("##MainMenuBar"))
		focusView = true;
	MainMenuBar();
	Toolbar();
	if (tabs.TookFocus())
		focusView = true;
	const bool showingGame = wasPlaying && !inspecting;
	const bool sceneDirty = app->scene->editingPrefab ? eProps->prefabs.edit.dirty : history->Dirty();
	tabs.Draw(showingGame ? "Game" : "Scene Editor", wasPlaying, !showingGame && sceneDirty);
	const EditorStatusBar::Action action = statusBar.Draw(drawer->enabled, console->enabled);
	if (action == EditorStatusBar::Action::Library)
		TogglePanel(*drawer);
	else if (action == EditorStatusBar::Action::Console)
		TogglePanel(*console);
	else if (statusBar.TookFocus())
		focusView = true;
	// The click that closes the task list does nothing else in the Scene.
	if (statusBar.DismissTasks())
		dismissing = true;
	palette.Draw(*this);
	gameView->DrawSettingsPopup();
	layouts.Dialogs(windows, maximizer);
	if (!Scripts::gameFocused && !SceneInputBlocked())
	{
		// A browser has no undo stack. Do not undo a Scene edit from the Vault.
		PanelEditor* focused = tabs.Focused();
		if (!focused)
			history->Shortcuts();
		else if (AssetEditor* editor = dynamic_cast<AssetEditor*>(focused))
			editor->Shortcuts();
		projectSettings->Shortcuts();
	}
	SyncPlayback();
	UpdateWindows();
	ImRect room = workspace.ViewArea();
	if (sceneView->enabled)
		room.Min.y += SceneToolbar::Height();
	DrawContext(room);
	overlays.Console(*console, room);
	if (sceneView->enabled)
		room.Max.x -= SceneNavigation::Width();
	if (overlays.EmberNotice(*ember, room))
	{
		OpenPanel(*ember);
	}
	vaultWindow->EndFrame();
	eProps->codeEditor->Dialogs();
	for (PanelEditor* panels : tabs.Editors())
	{
		if (AssetEditor* editor = dynamic_cast<AssetEditor*>(panels))
			editor->Dialogs();
	}
	if (audioMixer)
		audioMixer->Sync();
	projectSettings->Dialogs();
	history->End();
	imports.DrawDialog();
	DrawClosePrompt();

	EndRender();
	// Change layout metrics only between frames.
	if (frameTheme != eProps->colorMode)
	{
		eProps->SwitchColorMode();
	}
}

#pragma region EditorRender
void ModuleEditor::BeginRender()
{
	workspace.BeforeFrame();
	if (layouts.Pending())
	{
		tabs.Show(nullptr);
		workspace.SetCovered(false, maximizer);
		workspace.ForgetHidden();
		layouts.Apply(windows, maximizer);
	}
	ImGui_ImplVulkan_NewFrame();
	ImGui_ImplSDL3_NewFrame();
	ImGui::NewFrame();
	ImGuizmo::BeginFrame();

	workspace.AlignWindows();
}

void ModuleEditor::EndRender()
{
	// SDL3 no longer exposes monitor gamma. Dim only the editor viewport.
	const float brightness = NativeWindowProperties::Instance()->brightness;
	if (brightness < 1.0f)
	{
		ImGuiViewport* viewport = ImGui::GetMainViewport();
		ImGui::GetForegroundDrawList(viewport)->AddRectFilled(
			viewport->Pos, viewport->Pos + viewport->Size, ImGui::GetColorU32(ImVec4(0, 0, 0, 1.0f - brightness)));
	}
	ImGui::Render();
}
#pragma endregion Imgui Render methods

#pragma region GUI
const std::vector<ModuleEditor::WindowMenu>& ModuleEditor::WindowMenus()
{
	static const std::vector<WindowMenu> menus = {
		{"Editors", {{"Animation", "Animator", "Timeline"}, {"Code Editor"}, {"Vault"}}},
		{"Panels",
			{{"Hierarchy", "Inspector", "Library", "Console"}, {"Lighting", "Post-Processing", "Audio Mixer"}, {"History", "Find Usages"},
				{"Ember Chat", WindowEmberGameplay::Title, WindowEvolveEmber::Title}, {"Configuration", "Project Settings"}}}};
	return menus;
}

void ModuleEditor::MainMenuBar()
{
	if (titleBar.Begin())
	{
		// FILE
		if (ImGui::BeginMenu("File"))
		{
			projectSettings->FileMenu();
			if (ImGui::MenuItem("Exit", "ALT+F4"))
			{
				app->StopEngine();
			}
			ImGui::EndMenu();
		}

		history->Menu(tabs.Focused());
		auto item = [this](const char* title)
		{
			Window* window = PanelByTitle(title);
			// Editors with a tab wait for the end of Play.
			const bool available = !wasPlaying || !dynamic_cast<PanelEditor*>(window);
			if (window && ImGui::MenuItem(title, nullptr, window->enabled, available))
			{
				OpenPanel(*window);
			}
		};
		if (ImGui::BeginMenu("View"))
		{
			if (ImGui::MenuItem("Command Palette", "F3"))
				palette.Open();
			if (ImGui::MenuItem("Hide or Restore Tools", "Ctrl+Space"))
			{
				ToggleTools();
			}
			layouts.Menu();
			ImGui::EndMenu();
		}

		// EDITORS and PANELS
		for (const WindowMenu& menu : WindowMenus())
		{
			if (!ImGui::BeginMenu(menu.title))
				continue;
			for (const std::vector<const char*>& group : menu.groups)
			{
				if (&group != &menu.groups.front())
					ImGui::Separator();
				for (const char* title : group)
					item(title);
			}
			ImGui::EndMenu();
		}

		// HELP
		if (ImGui::BeginMenu("Help"))
		{
			item("Docs");
			if (ImGui::MenuItem("Visit Github", ""))
			{
				ShellExecute(0, 0, "https://github.com/MrIllas/Lightsteam-Engine", 0, 0, SW_SHOW);
			}

			item("About");

			ImGui::EndMenu();
		}

		const EditorTitleBar::Action action = titleBar.End(NativeWindowProperties::Instance()->title);
		if (action == EditorTitleBar::Action::RestoreFullscreen)
			ToggleFullscreen();
		else if (action == EditorTitleBar::Action::Close)
			app->StopEngine();
	}
}

void ModuleEditor::Toolbar()
{
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
		ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
	const float frame = ImGui::GetFrameHeight();
	const float height = ImTrunc(frame * 4 / 3);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
	const bool visible = ImGui::BeginViewportSideBar(toolbarName, ImGui::GetMainViewport(), ImGuiDir_Up, height, flags);
	ImGui::PopStyleColor();
	ImGui::PopStyleVar(2);

	bool chatOpened = false;
	if (visible)
	{
		const ImVec2 size = ImGui::GetWindowSize();
		const float emberWidth = ember->ToolbarWidth(size.x);
		if (emberWidth > 0)
		{
			ImGui::SetCursorPos({size.x - emberWidth, 0});
			if (ImGui::BeginChild("##EmberWork", {emberWidth, height}, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
			{
				chatOpened = ember->Toolbar();
			}
			ImGui::EndChild();
		}

		if (app->scene->editingPrefab)
		{
			const float margin = 8;
			ImGui::SetCursorPos({margin, ImTrunc((height - frame) * .5f)});
			PrefabEditor::Toolbar(emberWidth + margin);
		}
		else
		{
			PlaybackControls();
		}
		const ImVec2 bottom = ImGui::GetWindowPos() + ImVec2(0, height - 1);
		ImGui::GetWindowDrawList()->AddRectFilled(bottom, bottom + ImVec2(size.x, 1), ImGui::GetColorU32(ImGuiCol_Border));
	}
	ImGui::End();

	if (chatOpened)
		OpenPanel(*ember);
	else if (ImGui::TookFocus(toolbarName))
		focusView = true;
}

void ModuleEditor::PlaybackControls()
{
	const float side = ImTrunc(ImGui::GetFontSize() * 1.85f);
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const ImVec2 window = ImGui::GetWindowSize();
	ImGui::SetCursorPos({ImTrunc((window.x - 3 * side - 2 * spacing) * .5f), ImTrunc((window.y - side) * .5f)});

	const bool stopped = GameTime::IsStopped();
	const bool paused = GameTime::IsPaused();
	if (stopped)
	{
		if (PlaybackButton("Play", "F5", side, EditorTheme::Success))
			StartPlay();
	}
	else if (PlaybackButton("Stop", "F5", side, EditorTheme::Error))
	{
		ScriptUI::SetControl(Authoring::Control::Stop);
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(stopped);
	if (paused)
	{
		if (PlaybackButton("Resume", "F6", side, EditorTheme::Success))
			ScriptUI::SetControl(Authoring::Control::Resume);
	}
	else if (PlaybackButton("Pause", "F6", side, EditorTheme::Warning))
	{
		ScriptUI::SetControl(Authoring::Control::Pause);
	}
	ImGui::EndDisabled();

	ImGui::SameLine();
	ImGui::BeginDisabled(!paused);
	if (PlaybackButton("Step Frame", "F7", side, ImGui::GetStyleColorVec4(ImGuiCol_Text)))
	{
		ScriptUI::SetControl(Authoring::Control::Tick);
	}
	ImGui::EndDisabled();
}

bool ModuleEditor::PlaybackButton(const char* label, const char* shortcut, float side, ImVec4 emberColor)
{
	const ImVec4 color = eProps->colorMode == COLORMODE::LightsteamEmber ? emberColor : ImGui::GetStyleColorVec4(ImGuiCol_Text);
	const float padding = ImTrunc(side * .17f);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(padding, padding));
	const bool pressed = ImGui::ImageButton(label, Icon(label), ImVec2(side - 2 * padding, side - 2 * padding), {0, 0}, {1, 1}, {}, color);
	ImGui::PopStyleVar();
	ImGui::SetItemTooltip("%s (%s)", label, shortcut);
	return pressed;
}

void ModuleEditor::StartPlay()
{
	eProps->objectPicker.Finish([this]
	{
		if (!console->ReportPlay(Authoring::GetProject().SetControl(*app->scene, Authoring::Control::Play)))
		{
			OpenPanel(*console);
		}
	});
}

void ModuleEditor::ToggleFullscreen()
{
	NativeWindowProperties& native = *NativeWindowProperties::Instance();
	const bool fullscreen = SDL_GetWindowFlags(native.window) & SDL_WINDOW_FULLSCREEN;
	native.fullScreenDesktop = !fullscreen;
	native.ToggleFullscreenDesktop();
	if (fullscreen && !native.fullScreenDesktop)
	{
		native.fullscreen = false;
	}
}

void ModuleEditor::Shortcuts()
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	const ImGuiIO& io = context.IO;
	dismissing = false;
	if (ImGui::IsKeyPressed(ImGuiKey_F11, false))
		ToggleFullscreen();

	const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
	const bool busy = sceneView->Manipulating() || ImGui::GetDragDropPayload() || ImGui::GetTopMostPopupModal();
	eProps->objectPicker.HandleEscape();
	StepBack(busy);

	if (!busy && !popup)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_F5, false))
		{
			if (app->scene->Playing())
				ScriptUI::SetControl(Authoring::Control::Stop);
			else if (!app->scene->editingPrefab)
				StartPlay();
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_F6, false) && app->scene->Playing())
		{
			ScriptUI::SetControl(GameTime::IsPaused() ? Authoring::Control::Resume : Authoring::Control::Pause);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_F7, false) && GameTime::IsPaused())
		{
			ScriptUI::SetControl(Authoring::Control::Tick);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_F8, false) && app->scene->Playing())
			SwitchCamera();
		else if (ImGui::IsKeyPressed(ImGuiKey_F3, false) && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
		{
			palette.Open();
		}
		else if ((!io.WantTextInput || ember->Focused()) && !eProps->codeEditor->Owns(context.NavWindow) &&
			ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Space))
		{
			ToggleTools();
		}
	}

	const ImGuiWindow* hovered = context.HoveredWindow;
	const bool scene = hovered && hovered->ID == ImHashStr("Scene Editor");
	const bool allow = (!app->scene->Playing() || inspecting) && !busy;
	Window* inspector = PanelByTitle("Inspector");
	const EditorOverlays::Tool tool = overlays.Radial(allow, scene, Find().IsOpen(), inspector->enabled, ember->enabled, drawer->enabled,
		*ember, imports.Pending() || vaultWindow->Importing());
	switch (tool)
	{
		case EditorOverlays::Tool::Find:
			// Find searches the Scene, so return to it from another editor.
			if (tabs.Front())
				OpenPanel(*sceneView);
			Find().Toggle();
			break;
		case EditorOverlays::Tool::Inspector:
			TogglePanel(*inspector);
			break;
		case EditorOverlays::Tool::Ember:
			TogglePanel(*ember);
			break;
		case EditorOverlays::Tool::Library:
			TogglePanel(*drawer);
			break;
		default:
			break;
	}
}

void ModuleEditor::StepBack(bool busy)
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	const ImGuiID focused = context.NavWindow ? context.NavWindow->RootWindow->ID : 0;
	const bool chat = ember->enabled && focused == ImHashStr(ember->name.c_str());
	const bool library = drawer->enabled && focused == ImHashStr(drawer->name.c_str());
	if (chat)
		lastDrawer = ember;
	if (library)
		lastDrawer = drawer;

	// ImGui closes an open menu before the editor sees the key, so also check the last frame.
	const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
	const bool closedPopup = std::exchange(popupOpen, popup);
	if (!ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		return;
	// Escape first cancels menus, drags and picking. A running game keeps the key.
	if (busy || popup || closedPopup || ImGui::IsAnyMouseDown() || eProps->referencePick.Active() || Scripts::gameFocused)
		return;

	if (chat)
	{
		ember->StepBack();
		return;
	}
	if (library)
	{
		drawer->StepBack();
		return;
	}

	// These tools and any active field have their own use for the key.
	const bool taken = focused == ImHashStr("Inspector") || eProps->codeEditor->Owns(context.NavWindow) || focused == ImHashStr("##SceneFind");
	if (taken || context.ActiveId || context.ActiveIdPreviousFrame)
		return;
	if (lastDrawer && lastDrawer->enabled)
		lastDrawer->enabled = false;
	else if (ember->enabled)
		ember->enabled = false;
	else
		drawer->enabled = false;
}

bool ModuleEditor::SceneInputBlocked() const
{
	return dismissing || overlays.RadialOpen() || ImGui::GetTopMostPopupModal();
}

void ModuleEditor::ToggleTools()
{
	workspace.Toggle(maximizer, sceneView->enabled ? &Find() : nullptr);
	drawer->ResetSlide();
	ember->ResetSlide();
	focusView = true;
}

void ModuleEditor::TogglePanel(Window& window)
{
	if (maximizer.Maximized())
		maximizer.Restore();
	if (window.enabled)
		window.enabled = false;
	else
		OpenPanel(window);
}

void ModuleEditor::SyncPlayback()
{
	const bool playing = app->scene->Playing();
	if (wasPlaying == playing)
		return;

	sceneView->Deactivate();
	workspace.SetCovered(false, maximizer);
	lastFront = nullptr;
	workspace.SetPlaying(playing, maximizer);
	statusBar.CloseTasks();
	drawer->ResetSlide();
	ember->ResetSlide();
	Camera& camera = CameraProperties::Instance()->editorCamera;
	if (playing)
	{
		editCamera = std::make_unique<Camera>();
		editCamera->CopyView(camera);
	}
	else
	{
		camera.CopyView(*editCamera);
		editCamera.reset();
		camera.ResetMotion();
	}
	focusView = true;
	wasPlaying = playing;
	inspecting = false;
	visitedLive = false;
}

void ModuleEditor::SwitchCamera()
{
	if (!app->scene->Playing())
		return;
	inspecting = !inspecting;
	focusView = true;
	if (!inspecting)
	{
		sceneView->Deactivate();
		return;
	}
	if (!visitedLive)
	{
		visitedLive = true;
		CameraProperties* cameras = CameraProperties::Instance();
		gameView->PrepareView(GameRoom(), true);
		if (cameras->Bound(app->scene->generation))
		{
			Camera& camera = cameras->editorCamera;
			camera.frustum = cameras->gameView.frustum;
			camera.position = camera.frustum.pos;
			camera.reference = camera.frustum.pos + camera.frustum.front * 5.f;
			camera.ResetMotion();
		}
	}
}

void ModuleEditor::DrawContext(const ImRect& room)
{
	const float center = room.GetCenter().x;
	float top = room.Min.y + 8;
	if (Find().IsOpen() && inspecting)
	{
		const ImGuiWindow* panel = ImGui::FindWindowByName("##SceneFind");
		if (panel && panel->Active)
			top = ImMax(top, panel->Rect().Max.y + 6.f);
	}
	if (inspecting)
	{
		ImDrawList* draw = ImGui::GetForegroundDrawList(ImGui::GetMainViewport());
		const ImVec2 size = ImGui::CalcTextSize("LIVE");
		const float x = center - size.x * .5f;
		draw->AddRectFilled({x - 20, top}, {x + size.x + 14, top + size.y + 8}, IM_COL32(23, 23, 25, 218), 5.f);
		draw->AddCircleFilled({x - 9, top + 4 + size.y * .5f}, 4.f, ImGui::GetColorU32(EditorTheme::Error));
		draw->AddText({x, top + 4}, IM_COL32_WHITE, "LIVE");
	}
}

WindowHierarchy& ModuleEditor::Hierarchy() const
{
	return *static_cast<WindowHierarchy*>(PanelByTitle("Hierarchy"));
}

SceneFind& ModuleEditor::Find() const
{
	return sceneView->find;
}

void ModuleEditor::ShowInspector()
{
	OpenPanel(*PanelByTitle("Inspector"));
}

void ModuleEditor::ShowHierarchy()
{
	OpenPanel(Hierarchy());
}

Window* ModuleEditor::PanelByTitle(std::string_view title) const
{
	for (Window* window : windows)
	{
		if (window->name == title)
			return window;
	}
	return nullptr;
}

AddMenu::Entries ModuleEditor::Addable(const Window& host)
{
	AddMenu::Entries entries;
	const ImGuiWindow* place = ImGui::FindWindowByName(host.name.c_str());
	const ImGuiDockNode* node = place ? place->DockNode : nullptr;
	if (!node)
		return entries;
	for (const WindowMenu& menu : WindowMenus())
	{
		for (const std::vector<const char*>& group : menu.groups)
		{
			for (const char* title : group)
			{
				Window* panel = PanelByTitle(title);
				// The Library, Ember Chat and editors with a tab have places of their own.
				if (!panel || panel == drawer || panel == ember || dynamic_cast<PanelEditor*>(panel))
					continue;
				if (panel->enabled || panel->hidden)
					continue;
				AddMenu::Entry entry{title, title, "", title};
				entry.add = [this, panel, id = node->ID]
				{
					OpenPanel(*panel);
					panel->DockTo(id);
				};
				entries.push_back(std::move(entry));
			}
		}
	}
	return entries;
}

void ModuleEditor::OpenPanel(Window& window)
{
	if (PanelEditor* editor = dynamic_cast<PanelEditor*>(&window))
	{
		if (wasPlaying || !editor->Reopen())
			return;
		editor->enabled = true;
		if (editor->Docked())
		{
			tabs.Show(editor);
			focusView = true;
			return;
		}
	}
	if (&window == gameView || &window == sceneView)
	{
		tabs.Show(nullptr);
		if (wasPlaying && (&window == sceneView) != inspecting)
			SwitchCamera();
		focusView = true;
		return;
	}
	if (maximizer.Maximized() && maximizer.Maximized() != &window)
		maximizer.Restore();
	if (!window.enabled)
	{
		window.enabled = true;
		LOG(LOG_TYPE::ENGINE, "%s 'OPENED'", window.name.c_str());
	}

	// A window that was never drawn does not exist yet. It takes the focus when it appears.
	ImGui::SetWindowCollapsed(window.name.c_str(), false);
	ImGui::SetWindowFocus(window.name.c_str());
	if (&window == ember)
		ember->focus = true;
}

ImVec2 ModuleEditor::DrawerInset() const
{
	return {ember->VisibleWidth(), drawer->VisibleHeight()};
}

void ModuleEditor::AddEditor(PanelEditor& editor)
{
	windows.emplace_back(&editor);
	tabs.Add(editor);
	editor.selectTab = [this, &editor]
	{
		tabs.Show(&editor);
	};
}

bool ModuleEditor::CanQuit()
{
	if (closeAccepted)
	{
		closeAccepted = false;
		return ProjectHistory::current->Quit();
	}
	if (closeAwaitingSceneSave || !closeItems.empty())
		return false;
	if (app->scene->Playing())
	{
		if (ProjectHistory::current->Dirty())
			return ProjectHistory::current->Quit();
	}
	else if (!app->scene->editingPrefab)
	{
		ProjectHistory::current->CaptureEdit();
	}
	if (app->scene->editingPrefab && !PrefabEditor::Unsaved(*app->scene))
		PrefabEditor::DiscardForClose(*app->scene);
	CollectCloseItems();
	if (closeItems.empty())
		return ProjectHistory::current->Quit();
	closeError.clear();
	return false;
}

void ModuleEditor::CollectCloseItems()
{
	std::vector<CloseItem> previous = std::move(closeItems);
	closeItems.clear();
	auto wasChecked = [&](CloseItemKind kind, const std::string& key, AssetEditor* editor)
	{
		for (const CloseItem& item : previous)
		{
			if (item.kind == kind && item.key == key && item.editor == editor)
				return item.checked;
		}
		return true;
	};
	if (history->Dirty())
	{
		CloseItem item{CloseItemKind::Scene, {}, "Scene: " + history->UnsavedSceneLabel()};
		item.checked = wasChecked(item.kind, item.key, item.editor);
		closeItems.push_back(item);
	}
	if (app->scene->editingPrefab && PrefabEditor::Unsaved(*app->scene))
	{
		const std::string path = PrefabEditor::CurrentPath();
		CloseItem item{CloseItemKind::Prefab, path, "Prefab: " + path};
		item.checked = wasChecked(item.kind, item.key, item.editor);
		closeItems.push_back(item);
	}
	for (PanelEditor* panels : tabs.Editors())
	{
		AssetEditor* editor = dynamic_cast<AssetEditor*>(panels);
		if (!editor || !editor->Unsaved())
			continue;
		const std::string tab = editor->TabName();
		CloseItem item{CloseItemKind::AssetEditor, tab, editor->name + ": " + tab, editor};
		item.checked = wasChecked(item.kind, item.key, item.editor);
		closeItems.push_back(item);
	}
	if (eProps->codeEditor)
	{
		for (const std::string& path : eProps->codeEditor->UnsavedPaths())
		{
			CloseItem item{CloseItemKind::Code, path, "Code: " + path};
			item.checked = wasChecked(item.kind, item.key, item.editor);
			closeItems.push_back(item);
		}
	}
}

bool ModuleEditor::SaveCloseItem(CloseItem& item, std::string& error, bool& deferredScene)
{
	switch (item.kind)
	{
		case CloseItemKind::Scene:
			if (app->scene->CurrentPath().empty())
			{
				deferredScene = true;
				return true;
			}
			return history->SaveSceneForClose(error);
		case CloseItemKind::Prefab:
			return PrefabEditor::SaveForClose(*app->scene, error);
		case CloseItemKind::AssetEditor:
			return item.editor && item.editor->SaveForClose(error);
		case CloseItemKind::Code:
			return eProps->codeEditor && eProps->codeEditor->SaveForClose(item.key, error);
	}
	return true;
}

void ModuleEditor::SaveClosePrompt()
{
	closeError.clear();
	bool deferredScene = false;
	std::string error;
	for (CloseItem& item : closeItems)
	{
		if (item.kind != CloseItemKind::Prefab)
			continue;
		if (!item.checked)
		{
			DiscardCloseItem(item);
			break;
		}
		if (!SaveCloseItem(item, error, deferredScene))
		{
			closeError = error;
			CollectCloseItems();
			return;
		}
		break;
	}
	for (CloseItem& item : closeItems)
	{
		if (item.kind == CloseItemKind::Prefab || !item.checked)
			continue;
		if (!SaveCloseItem(item, error, deferredScene))
		{
			closeError = error;
			CollectCloseItems();
			return;
		}
	}
	if (deferredScene)
	{
		closeAwaitingSceneSave = true;
		projectSettings->sceneSaveFinished = [this](bool saved, const std::string& message)
		{
			CloseSceneSaveFinished(saved, message);
		};
		ImGui::CloseCurrentPopup();
		projectSettings->Choose("Save Scene As");
		return;
	}
	for (const CloseItem& item : closeItems)
	{
		if (item.checked || item.kind == CloseItemKind::Prefab)
			continue;
		DiscardCloseItem(item);
	}
	CollectCloseItems();
	if (!closeItems.empty())
		return;
	closeError.clear();
	ImGui::CloseCurrentPopup();
	AcceptClose();
}

void ModuleEditor::DiscardCloseItem(const CloseItem& item)
{
	switch (item.kind)
	{
		case CloseItemKind::Scene:
			history->DiscardSceneForClose();
			break;
		case CloseItemKind::Prefab:
			PrefabEditor::DiscardForClose(*app->scene);
			break;
		case CloseItemKind::AssetEditor:
			if (item.editor)
				item.editor->DiscardForClose();
			break;
		case CloseItemKind::Code:
			if (eProps->codeEditor)
				eProps->codeEditor->DiscardForClose(item.key);
			break;
	}
}

void ModuleEditor::DiscardClosePrompt()
{
	for (const CloseItem& item : closeItems)
	{
		if (item.kind == CloseItemKind::Prefab)
			DiscardCloseItem(item);
	}
	for (const CloseItem& item : closeItems)
	{
		if (item.kind == CloseItemKind::Scene)
			DiscardCloseItem(item);
	}
	for (const CloseItem& item : closeItems)
	{
		if (item.kind != CloseItemKind::Prefab && item.kind != CloseItemKind::Scene)
			DiscardCloseItem(item);
	}
	CollectCloseItems();
	if (!closeItems.empty())
		return;
	closeError.clear();
	ImGui::CloseCurrentPopup();
	AcceptClose();
}

void ModuleEditor::CloseSceneSaveFinished(bool saved, const std::string& error)
{
	if (!closeAwaitingSceneSave)
		return;
	closeAwaitingSceneSave = false;
	if (!saved)
	{
		if (!error.empty())
		{
			closeError = error;
			CollectCloseItems();
		}
		else
		{
			closeItems.clear();
			closeError.clear();
		}
		return;
	}
	for (const CloseItem& item : closeItems)
	{
		if (!item.checked && item.kind != CloseItemKind::Prefab)
			DiscardCloseItem(item);
	}
	closeItems.clear();
	closeError.clear();
	AcceptClose();
}

void ModuleEditor::AcceptClose()
{
	closeItems.clear();
	closeError.clear();
	closeAccepted = true;
	app->StopEngine();
}

void ModuleEditor::DrawClosePrompt()
{
	constexpr const char* title = "Unsaved Changes";
	if (closeItems.empty() || closeAwaitingSceneSave)
		return;
	if (!ImGui::IsPopupOpen(title))
	{
		if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
			return;
		ImGui::OpenPopup(title);
	}
	ImGui::SetNextWindowSizeConstraints({0, 0}, {ImGui::GetFontSize() * 40, ImGui::GetMainViewport()->Size.y * .8f});
	if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
		return;
	ImGui::TextUnformatted("Save changes before closing?");
	ImGui::TextDisabled("Checked items are saved. Unchecked items are discarded.");
	if (!closeError.empty())
	{
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Error);
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34);
		ImGui::TextWrapped("%s", closeError.c_str());
		ImGui::PopTextWrapPos();
		ImGui::PopStyleColor();
	}
	const float row = ImGui::GetFrameHeightWithSpacing();
	const float height = ImMin(row * float(closeItems.size()) + 4.f, ImGui::GetFontSize() * 16.f);
	if (ImGui::BeginChild("##items", {ImGui::GetFontSize() * 36, height}, ImGuiChildFlags_Borders))
	{
		for (size_t i = 0; i < closeItems.size(); ++i)
		{
			CloseItem& item = closeItems[i];
			ImGui::PushID(int(i));
			ImGui::Checkbox("##save", &item.checked);
			ImGui::SameLine();
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(item.label.c_str());
			if (ImGui::IsItemHovered())
				ImGui::SetItemTooltip("%s", item.label.c_str());
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
	const bool save = ImGui::Button("Save", {110, 0});
	if (ImGui::IsWindowAppearing())
		ImGui::SetItemDefaultFocus();
	ImGui::SameLine();
	const bool discard = ImGui::Button("Don't Save", {110, 0});
	ImGui::SameLine();
	const bool cancel = ImGui::Button("Cancel", {110, 0}) || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	if (save)
	{
		SaveClosePrompt();
		ImGui::EndPopup();
		return;
	}
	if (discard)
	{
		DiscardClosePrompt();
		ImGui::EndPopup();
		return;
	}
	if (cancel)
	{
		closeItems.clear();
		closeError.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

ImVec2 ModuleEditor::GameRoom() const
{
	if (wasPlaying)
		return workspace.ViewArea().GetSize();
	// Play starts with all tools closed, so camera previews keep the full size until then.
	return ImGui::GetMainViewport()->WorkSize;
}

void ModuleEditor::UpdateWindows()
{
	thumbnails.BeginFrame();
	PanelEditor* front = wasPlaying ? nullptr : tabs.Front();
	if (front != lastFront)
	{
		if (!lastFront)
			sceneView->Deactivate();
		lastFront = front;
		focusView = true;
	}
	workspace.SetCovered(front != nullptr, maximizer);
	drawer->SlideDrawer();
	ember->SlideDrawer();
	workspace.DrawDockSpace(DrawerInset());
	maximizer.BeginPanels();
	const ImRect& area = workspace.ViewArea();
	sceneView->area = gameView->area = area;
	for (PanelEditor* editor : tabs.Editors())
		editor->area = area;
	sceneView->taskListHeight = statusBar.DrawTaskList(area);
	drawer->rightInset = ember->VisibleWidth();

	Scripts::gameFocused = false;
	sceneView->enabled = !front && (!wasPlaying || inspecting);
	gameView->enabled = wasPlaying && !inspecting;
	if (focusView)
	{
		ImGui::SetNextWindowFocus();
		focusView = false;
	}
	if (gameView->enabled)
		gameView->Update();
	else
	{
		sceneView->gameResolution = gameView->PrepareView(GameRoom(), wasPlaying);
		if (front)
			front->Update();
		else
			sceneView->Update();
	}

	for (Window* panel : windows)
	{
		if (panel == drawer || panel == ember || !panel->enabled)
			continue;
		if (panel->Backdrop() || (wasPlaying && dynamic_cast<PanelEditor*>(panel)))
			continue;
		EditorWorkspace::Place(*panel);
		panel->Update();
	}
	tabs.DropTarget();
	drawer->DrawDrawer();
	if (drawer->Sliding())
		statusBar.Raise();
	ember->DrawDrawer();
	workspace.DrawShadows();
	eProps->objectPicker.Draw();

	AudioEditor::FinishPreview(*app->audio);
	AudioEditor::StoreFinishedEdit();
	maximizer.EndPanels();
}
#pragma endregion Gui Elements of the editor

#pragma region Save/Load Settings

void ModuleEditor::LoadSettingsData(pugi::xml_node& load)
{
	for (int i = 0; i < windows.size(); ++i)
	{
		const pugi::xml_node node = load.child(windows[i]->SettingsKey());
		windows[i]->enabled = node.attribute("value").as_bool();
		windows[i]->tabBarHidden = node.attribute("tabBarHidden").as_bool();
		if (windows[i] == docs)
			docs->Load(node);
		if (windows[i] == ember)
			ember->LoadSettings(node);
		if (windows[i] == gameplay)
			gameplay->Load(node);
		if (WindowLibrary* library = dynamic_cast<WindowLibrary*>(windows[i]))
			library->LoadZoom(node);
		if (WindowConsole* console = dynamic_cast<WindowConsole*>(windows[i]))
			console->LoadFilters(node);
		if (WindowInspector* inspector = dynamic_cast<WindowInspector*>(windows[i]))
			inspector->LoadSettings(node);
		if (PanelEditor* editor = dynamic_cast<PanelEditor*>(windows[i]))
			editor->LoadSettings(node);
	}

	eProps->objectPicker.LoadSettings(load.child("ObjectPicker"));

	workspace.Start();
	sceneView->enabled = true;
	gameView->enabled = false;

	// Editor Properties
	eProps->codeEditor->showWhitespace = load.child(eProps->codeEditor->SettingsKey()).attribute("showWhitespace").as_bool(true);
	eProps->colorMode = EditorTheme::Load(load);
	eProps->SwitchColorMode();
}

void ModuleEditor::SaveSettingsData(pugi::xml_node& save)
{
	for (int i = 0; i < windows.size(); ++i)
	{
		const char* key = windows[i]->SettingsKey();
		pugi::xml_node node = save.child(key);
		if (!node)
			node = save.append_child(key);
		if (!node.attribute("value"))
			node.append_attribute("value");
		node.attribute("value") = workspace.SavedOpen(*windows[i]);
		if (!node.attribute("tabBarHidden"))
			node.append_attribute("tabBarHidden");
		node.attribute("tabBarHidden") = windows[i]->tabBarHidden;
		if (windows[i] == docs)
			docs->Save(node);
		if (windows[i] == ember)
			ember->SaveSettings(node);
		if (windows[i] == gameplay)
			gameplay->Save(node);
		if (WindowLibrary* library = dynamic_cast<WindowLibrary*>(windows[i]))
			library->SaveZoom(node);
		if (WindowConsole* console = dynamic_cast<WindowConsole*>(windows[i]))
			console->SaveFilters(node);
		if (WindowInspector* inspector = dynamic_cast<WindowInspector*>(windows[i]))
			inspector->SaveSettings(node);
		if (PanelEditor* editor = dynamic_cast<PanelEditor*>(windows[i]))
			editor->SaveSettings(node);
		if (windows[i] == eProps->codeEditor)
		{
			if (!node.attribute("showWhitespace"))
				node.append_attribute("showWhitespace");
			node.attribute("showWhitespace") = eProps->codeEditor->showWhitespace;
		}
	}

	pugi::xml_node picker = save.child("ObjectPicker");
	if (!picker)
		picker = save.append_child("ObjectPicker");
	eProps->objectPicker.SaveSettings(picker);
	EditorTheme::Save(save, eProps->colorMode);
}

#pragma endregion Save& Load of Settings
