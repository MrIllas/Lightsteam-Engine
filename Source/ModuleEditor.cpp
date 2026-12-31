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
#include "WindowDocs.h"
#include "WindowEvolveEmber.h"
#include "WindowConfiguration.h"
#include "WindowProjectSettings.h"
#include "WindowConsole.h"
#include "WindowScene.h"
#include "WindowGame.h"
#include "WindowHierarchy.h"
#include "WindowAnimation.h"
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
	if (instance == nullptr) instance = new EditorProperties();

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
	auto& style = ImGui::GetStyle();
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
	for (SDL_Scancode key : {SDL_SCANCODE_F3, SDL_SCANCODE_F5, SDL_SCANCODE_F6,
		SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F11})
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
		auto handle = TextureImporter::ImportResourceIcon(std::string("Resources/icons/") + file, monochrome);
		if (!handle) return;
		iconTextures.push_back(handle);
		for (auto label : labels)
		{
			icons.emplace(label, handle);
		}
	};
	WindowVault::LoadIcons(load);
	load("Windows/window_about.png", {"About"});
	load("Windows/window_ai.png", {"AI", WindowAIChat::Title, WindowEvolveEmber::Title});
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
	auto it = icons.find(label);
	return it == icons.end() ? 0 : Graphics::UiTexture(it->second);
}

bool ModuleEditor::Start()
{
	LoadIcons();
	ImGui::SetLabelIconProvider(this, [](void* data, const char* label) -> ImTextureID
	{
		return static_cast<ModuleEditor*>(data)->Icon(label);
	});

	// Create Windows
	auto* configuration = new WindowConfiguration(*ai);
	windows.emplace_back(configuration);
	projectSettings = new WindowProjectSettings(*app->scene);
	windows.emplace_back(projectSettings);
	auto* scene = SceneProperties::Instance();
	scene->scenePath = Projects::StartupScene(projectSettings->settings, projectSettings->loaded);
	if (scene->scenePath == "Assets/Scenes/Main.sc") Projects::PrepareRenderingShowcase(*app->resources);
	scene->loadSceneRequest = true;
	if (scene->scenePath == "Assets/Scenes/Main.sc")
	{
		auto* root = FileSystemProperties::Instance()->rootFolder;
		ProjectManager::FolderSystemUpdate(root, true);
		for (auto* folder : root->children)
		{
			if (folder->path == "Assets/Scenes") ProjectManager::FolderSystemUpdate(folder);
		}
	}
	projectSettings->instructions.skills = &ai->skills;
	console = new WindowConsole();
	sceneView = new WindowScene(*app, true);
	gameView = new WindowGame(*app);
	windows.emplace_back(console);
	windows.emplace_back(sceneView);
	windows.emplace_back(gameView);
	auto* hierarchy = new WindowHierarchy();
	gameView->revealCamera = [this, hierarchy](GameObject* object)
	{
		hierarchy->Reveal(object);
		OpenPanel(*hierarchy);
	};
	hierarchy->createEmber = [this](GameObject* parent) { Primitives::PlaceEmber(*app->resources, parent); };
	windows.emplace_back(hierarchy);
	auto* library = new WindowLibrary(thumbnails);
	drawer = library;
	eProps->objectPicker.library = library;
	eProps->objectPicker.thumbnails = &thumbnails;
	windows.emplace_back(new WindowInspector(projectSettings->settings.game, library));
	windows.emplace_back(library);
	auto* usages = new WindowUsages();
	windows.emplace_back(usages);
	library->revealLibrary = [this, library] { OpenPanel(*library); };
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
		if (!library->RevealFile(path, true)) return false;
		OpenPanel(*PanelByTitle("Inspector"));
		return true;
	};
	usages->revealSettings = [this] { OpenPanel(*projectSettings); };
	eProps->codeEditor = new WindowCodeEditor(*app);
	windows.emplace_back(eProps->codeEditor);
	ember = new WindowAIChat(*ai, [configuration] { configuration->OpenEmber(); });
	windows.emplace_back(ember);
	vaultWindow = new WindowVault(*ai, *app->audio, &ember->Vault());
	vaultWindow->directory = vaultDirectory;
	vaultWindow->scenePreviews = &thumbnails.scenes;
	windows.emplace_back(vaultWindow);
	audioMixer = new WindowAudioMixer(*projectSettings);
	windows.emplace_back(audioMixer);
	auto* lighting = new WindowLighting(*app->scene);
	windows.emplace_back(lighting);
	eProps->openLighting = [this, lighting] { OpenPanel(*lighting); };
	WindowPostProcessing* postProcessing = new WindowPostProcessing(*app->scene);
	windows.emplace_back(postProcessing);
	eProps->openPostProcessing = [this, postProcessing] { OpenPanel(*postProcessing); };
	for (auto title : {"Animation", "Animator", "Timeline"}) windows.emplace_back(new WindowAnimation(title));
	vaultWindow->revealVault = [this] { OpenPanel(*vaultWindow); };
	library->showLicense = [this](const std::string& path, const std::string& id) { vaultWindow->ProjectLicense(path, id); };
	library->importVault = [this](const std::string& path)
	{
		OpenPanel(*vaultWindow);
		vaultWindow->ImportInto(path);
	};
	docs = new WindowDocs();
	windows.emplace_back(docs);
	ember->chatSession.manual = &docs->manual;
	ember->openDocs = [this](const std::string& target) { docs->Open(target); };
	docs->quote = [this](const std::string& text)
	{
		ember->enabled = ember->focus = true;
		ember->browser.visible = false;
		ember->chatSession.Quote(text);
		if (ImGui::FindWindowByName(WindowAIChat::Title)) ImGui::SetWindowFocus(WindowAIChat::Title);
	};
	windows.emplace_back(new WindowAbout());
	history = new ProjectHistory(*app, *static_cast<WindowLibrary*>(PanelByTitle("Library")), *eProps->codeEditor, *projectSettings);
	eProps->objectPicker.record = [this] { history->CaptureEdit(); };
	windows.emplace_back(history);
	ember->drawHistory = [this](const Ember::Conversation& chat) { history->DrawChatHistoryMenu(chat); };
	ember->sceneDirty = [this] { return history->Dirty(); };
	hierarchy->sceneDirty = ember->sceneDirty;
	ember->saveScene = [this] { history->SaveCurrent(); };
	app->scene->beforeSave = [this](const std::string& path) { history->CheckSave(path); };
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
	app->input->chatDrop = [this](const char* path, float x, float y) { return vaultWindow->Drop(path, x, y) || ember->Drop(path, x, y); };

	// START Standard windows
	for (int i = 0; i < windows.size(); ++i)
	{
		windows[i]->Start();
	}

	app->canQuit = [] { return ProjectHistory::current->Quit(); };
	layouts.Load();
	Graphics::InitUI();

	return true;
}

bool ModuleEditor::CleanUp()
{
	if (app->SaveOnExit() && projectSettings) projectSettings->SavePending();
	app->input->chatDrop = {};
	app->fileSystem->onDrop = {};
	app->renderer3D->afterPresent = {};
	if (ember && ember->chatSession.editor.cancelCapture) ember->chatSession.editor.cancelCapture(0);
	if (vaultWindow) vaultWindow->Shutdown();
	if (ember) ember->Shutdown();
	eProps->hierarchy.Close();
	eProps->reflectionCapture.Reset();
	ai->CleanUp();
	Gizmos::Shutdown();
	MeshImporter::CleanUp();
	app->canQuit = nullptr;
	if (auto* context = ImGui::GetCurrentContext())
	{
		ImGui::SetLabelIconProvider(nullptr, nullptr);
		maximizer.Restore();
		workspace.SetPlaying(false, maximizer);
		workspace.BeforeFrame();
		if (!app->SaveOnExit()) context->IO.IniFilename = nullptr;
	}
	for (auto handle : iconTextures)
	{
		Graphics::Destroy(handle);
	}
	iconTextures.clear();
	icons.clear();
	EmberTranscript::ClearImages();
	thumbnails.Clear();
	Graphics::ShutdownUI();
	if (ImGui::GetCurrentContext()) ImGui::DestroyContext();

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
			if (SDL_GetMouseFocus() != NativeWindowProperties::Instance()->window) Scripts::gameFocused = false;
			ImVec2 mouse;
			SDL_GetGlobalMouseState(&mouse.x, &mouse.y);
			const ImVector<ImGuiWindow*>& stack = ImGui::GetCurrentContext()->Windows;
			for (int i = stack.Size - 1; i >= 0; --i)
			{
				const ImGuiWindow* window = stack[i];
				if (!window->Active || window->Hidden || window->Viewport != ImGui::GetMainViewport() ||
					(window->Flags & ImGuiWindowFlags_NoMouseInputs) || !window->OuterRectClipped.Contains(mouse)) continue;
				if (window->RootWindow->ID != ImHashStr("Game")) Scripts::gameFocused = false;
				break;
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
	thumbnails.scenes.Record();
	thumbnails.models.Record();

	return UPDATE_CONTINUE;
}

void ModuleEditor::RegisterWindow(Window& window)
{
	windows.emplace_back(&window);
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
	Shortcuts();
	// Checked a frame later, so a panel opened from the menu keeps the focus.
	if (ImGui::TookFocus("##MainMenuBar")) focusView = true;
	MainMenuBar();
	Toolbar();
	if (statusBar.Draw(drawer->enabled)) TogglePanel(*drawer);
	else if (statusBar.TookFocus()) focusView = true;
	// The click that closes the task list does nothing else in the Scene.
	if (statusBar.DismissTasks()) dismissing = true;
	palette.Draw(*this);
	layouts.Dialogs(windows, maximizer);
	if (!Scripts::gameFocused && !SceneInputBlocked())
	{
		history->Shortcuts();
		projectSettings->Shortcuts();
	}
	SyncPlayback();
	UpdateWindows();
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float topInset = viewport->WorkPos.y - viewport->Pos.y + (sceneView->enabled ? SceneToolbar::Height() : 0.f);
	DrawContext(topInset);
	const float rightInset = ember->VisibleWidth();
	overlays.Console(*console, topInset, rightInset);
	if (overlays.EmberNotice(*ember, topInset, rightInset + (sceneView->enabled ? SceneNavigation::Width() : 0.f)))
	{
		OpenPanel(*ember);
	}
	vaultWindow->EndFrame();
	eProps->codeEditor->Dialogs();
	if (audioMixer) audioMixer->Sync();
	projectSettings->Dialogs();
	history->End();
	imports.DrawDialog();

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
		auto* code = eProps->codeEditor;
		workspace.ForgetHidden();
		layouts.Apply(windows, maximizer, code->Dirty() ? code : nullptr);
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
		ImGui::GetForegroundDrawList(viewport)->AddRectFilled(viewport->Pos, viewport->Pos + viewport->Size,
			ImGui::GetColorU32(ImVec4(0, 0, 0, 1.0f - brightness)));
	}
	ImGui::Render();
}
#pragma endregion Imgui Render methods

#pragma region GUI
const std::vector<ModuleEditor::ViewGroup>& ModuleEditor::ViewGroups()
{
	static const auto groups = []
	{
		std::vector<ViewGroup> result;
		for (auto group : Ember::windowGroups)
		{
			if (group.members == Ember::Access::About) continue;
			auto& menus = result.emplace_back(ViewGroup{group.title, {}}).panels;
			for (auto panel : Ember::panels)
			{
				if (panel.bit == Ember::Access::Game || panel.bit == Ember::Access::Scene) continue;
				if (group.members & panel.bit) menus.push_back(panel.title);
			}
			if (group.members & Ember::Access::Library)
			{
				menus.insert(menus.end(), {"Vault", "History", "Find Usages", "Audio Mixer", "Animation", "Animator", "Timeline"});
			}
			if (group.members & Ember::Access::Chat) menus.push_back(WindowEvolveEmber::Title);
		}
		result.emplace_back(ViewGroup{"Rendering", {"Lighting", "Post-Processing"}});
		return result;
	}();
	return groups;
}

void ModuleEditor::MainMenuBar()
{
	if (ImGui::BeginMainMenuBar())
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

		history->Menu();
		auto item = [this](const char* title)
		{
			Window* window = PanelByTitle(title);
			if (window && ImGui::MenuItem(title, nullptr, window->enabled))
			{
				OpenPanel(*window);
			}
		};
		if (ImGui::BeginMenu("View"))
		{
			if (ImGui::MenuItem("Command Palette", "F3")) palette.Open();
			if (ImGui::MenuItem("Hide or Restore Tools", "Ctrl+Space"))
			{
				ToggleTools();
			}
			layouts.Menu();
			ImGui::Separator();
			for (const ViewGroup& group : ViewGroups())
			{
				if (!ImGui::BeginMenu(group.title)) continue;
				for (const char* title : group.panels) item(title);
				ImGui::EndMenu();
			}
			ImGui::EndMenu();
		}

		if (ImGui::BeginMenu("Scene"))
		{
			if (ImGui::MenuItem("Focus Selection", "F", false, SceneProperties::Instance()->GetSelectedGO() != nullptr))
				EditorHierarchy::Focus();
			if (ImGui::MenuItem("Fullscreen", "F11", NativeWindowProperties::Instance()->fullScreenDesktop)) ToggleFullscreen();
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Play"))
		{
			const bool stopped = GameTime::IsStopped();
			const bool paused = GameTime::IsPaused();
			if (ImGui::MenuItem(stopped ? "Play" : "Stop", "F5", false, !app->scene->editingPrefab))
			{
				if (stopped) StartPlay();
				else ScriptUI::SetControl(Authoring::Control::Stop);
			}
			if (ImGui::MenuItem(paused ? "Resume" : "Pause", "F6", false, !stopped))
				ScriptUI::SetControl(paused ? Authoring::Control::Resume : Authoring::Control::Pause);
			if (ImGui::MenuItem("Step Frame", "F7", false, paused)) ScriptUI::SetControl(Authoring::Control::Tick);
			if (ImGui::MenuItem(inspecting ? "Return to Game" : "Inspect Scene", "F8", false, !stopped)) SwitchCamera();
			if (ImGui::BeginMenu("Game View"))
			{
				gameView->DrawSettings();
				ImGui::EndMenu();
			}
			const Scripts::Json status = Authoring::GetProject().Status();
			ImGui::TextDisabled("C#  %s", status.value("state", "").c_str());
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

		if (NativeWindowProperties::Instance()->fullScreenDesktop)
		{
			const ImVec2 button(ImGui::GetFrameHeight() * 1.4f, ImGui::GetFrameHeight());
			const float space = 3 * button.x + 2 * ImGui::GetStyle().ItemSpacing.x + 8;
			ImGui::SetCursorPosX(ImMax(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - space));
			if (ImGui::Button("-", button)) SDL_MinimizeWindow(NativeWindowProperties::Instance()->window);
			ImGui::SetItemTooltip("Minimize");
			if (ImGui::Button("[]", button)) ToggleFullscreen();
			ImGui::SetItemTooltip("Restore (F11)");
			if (ImGui::Button("X", button)) app->StopEngine();
			ImGui::SetItemTooltip("Exit");
		}
		ImGui::EndMainMenuBar();
	}
}

void ModuleEditor::Toolbar()
{
	constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus |
		ImGuiWindowFlags_NoNav;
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

	if (chatOpened) OpenPanel(*ember);
	else if (ImGui::TookFocus(toolbarName)) focusView = true;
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
		if (PlaybackButton("Play", "F5", side, EditorTheme::Success)) StartPlay();
	}
	else if (PlaybackButton("Stop", "F5", side, EditorTheme::Error))
	{
		ScriptUI::SetControl(Authoring::Control::Stop);
	}

	ImGui::SameLine();
	ImGui::BeginDisabled(stopped);
	if (paused)
	{
		if (PlaybackButton("Resume", "F6", side, EditorTheme::Success)) ScriptUI::SetControl(Authoring::Control::Resume);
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
	auto& native = *NativeWindowProperties::Instance();
	const bool fullscreen = SDL_GetWindowFlags(native.window) & SDL_WINDOW_FULLSCREEN;
	native.fullScreenDesktop = !fullscreen;
	native.ToggleFullscreenDesktop();
	if (fullscreen && !native.fullScreenDesktop)
	{
		native.fullscreen = false;
		native.borderless = false;
		native.ToggleBorderless();
	}
}

void ModuleEditor::Shortcuts()
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	const ImGuiIO& io = context.IO;
	dismissing = false;
	if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) ToggleFullscreen();

	const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
	const bool busy = sceneView->Manipulating() || ImGui::GetDragDropPayload() || ImGui::GetTopMostPopupModal();
	eProps->objectPicker.HandleEscape();
	StepBack(busy);

	if (!busy && !popup)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_F5, false))
		{
			if (app->scene->Playing()) ScriptUI::SetControl(Authoring::Control::Stop);
			else if (!app->scene->editingPrefab) StartPlay();
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_F6, false) && app->scene->Playing())
		{
			ScriptUI::SetControl(GameTime::IsPaused() ? Authoring::Control::Resume : Authoring::Control::Pause);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_F7, false) && GameTime::IsPaused())
		{
			ScriptUI::SetControl(Authoring::Control::Tick);
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_F8, false) && app->scene->Playing()) SwitchCamera();
		else if (ImGui::IsKeyPressed(ImGuiKey_F3, false) && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
		{
			palette.Open();
		}
		else if ((!io.WantTextInput || ember->Focused()) &&
			(!context.NavWindow || context.NavWindow->RootWindow->ID != ImHashStr("Code Editor")) &&
			ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Space))
		{
			ToggleTools();
		}
	}

	const ImGuiWindow* hovered = context.HoveredWindow;
	const bool scene = hovered && hovered->ID == ImHashStr("Scene");
	const bool allow = scene && (!app->scene->Playing() || inspecting) && !busy;
	Window* inspector = PanelByTitle("Inspector");
	const EditorOverlays::Tool tool = overlays.Radial(allow, Find().IsOpen(), inspector->enabled, ember->enabled,
		drawer->enabled, *ember, imports.Pending() || vaultWindow->Importing());
	switch (tool)
	{
		case EditorOverlays::Tool::Find: Find().Toggle(); break;
		case EditorOverlays::Tool::Inspector: TogglePanel(*inspector); break;
		case EditorOverlays::Tool::Ember: TogglePanel(*ember); break;
		case EditorOverlays::Tool::Library: TogglePanel(*drawer); break;
		default: break;
	}
}

void ModuleEditor::StepBack(bool busy)
{
	const ImGuiContext& context = *ImGui::GetCurrentContext();
	const ImGuiID focused = context.NavWindow ? context.NavWindow->RootWindow->ID : 0;
	const bool chat = ember->enabled && focused == ImHashStr(ember->name.c_str());
	const bool library = drawer->enabled && focused == ImHashStr(drawer->name.c_str());
	if (chat) lastDrawer = ember;
	if (library) lastDrawer = drawer;

	// ImGui closes an open menu before the editor sees the key, so also check the last frame.
	const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
	const bool closedPopup = std::exchange(popupOpen, popup);
	if (!ImGui::IsKeyPressed(ImGuiKey_Escape, false)) return;
	// Escape first cancels menus, drags and picking. A running game keeps the key.
	if (busy || popup || closedPopup || ImGui::IsAnyMouseDown() || eProps->referencePick.Active() || Scripts::gameFocused) return;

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
	const bool taken = focused == ImHashStr("Inspector") || focused == ImHashStr("Code Editor") || focused == ImHashStr("##SceneFind");
	if (taken || context.ActiveId || context.ActiveIdPreviousFrame) return;
	if (lastDrawer && lastDrawer->enabled) lastDrawer->enabled = false;
	else if (ember->enabled) ember->enabled = false;
	else drawer->enabled = false;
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
	if (maximizer.Maximized()) maximizer.Restore();
	if (window.enabled) window.enabled = false;
	else OpenPanel(window);
}

void ModuleEditor::SyncPlayback()
{
	const bool playing = app->scene->Playing();
	if (wasPlaying == playing) return;

	sceneView->Deactivate();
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
	if (!app->scene->Playing()) return;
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

void ModuleEditor::DrawContext(float topInset)
{
	ImGuiViewport* viewport = ImGui::GetMainViewport();
	const float width = viewport->Size.x - ember->VisibleWidth();
	const float center = viewport->Pos.x + width * .5f;
	float top = viewport->Pos.y + 8 + topInset;
	if (Find().IsOpen() && inspecting)
	{
		const ImGuiWindow* panel = ImGui::FindWindowByName("##SceneFind");
		if (panel && panel->Active) top = ImMax(top, panel->Rect().Max.y + 6.f);
	}
	if (inspecting)
	{
		ImDrawList* draw = ImGui::GetForegroundDrawList(viewport);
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
	for (auto* window : windows)
	{
		if (window->name == title) return window;
	}
	return nullptr;
}

void ModuleEditor::OpenPanel(Window& window)
{
	if (&window == gameView || &window == sceneView)
	{
		if (wasPlaying && (&window == sceneView) != inspecting) SwitchCamera();
		focusView = true;
		return;
	}
	if (maximizer.Maximized() && maximizer.Maximized() != &window) maximizer.Restore();
	if (auto* inspector = dynamic_cast<WindowInspector*>(&window)) inspector->Open();
	if (!window.enabled)
	{
		window.enabled = true;
		LOG(LOG_TYPE::ENGINE, "%s 'OPENED'", window.name.c_str());
	}

	// A window that was never drawn does not exist yet. It takes the focus when it appears.
	ImGui::SetWindowCollapsed(window.name.c_str(), false);
	ImGui::SetWindowFocus(window.name.c_str());
	if (&window == ember) ember->focus = true;
}

ImVec2 ModuleEditor::DrawerInset() const
{
	return {ember->VisibleWidth(), drawer->VisibleHeight()};
}

ImVec2 ModuleEditor::GameRoom() const
{
	ImVec2 room = ImGui::GetMainViewport()->WorkSize;
	// Play starts with both drawers closed, so camera previews keep the full size until then.
	if (wasPlaying) room = room - DrawerInset();
	return room;
}

void ModuleEditor::UpdateWindows()
{
	thumbnails.BeginFrame();
	maximizer.BeginPanels();
	drawer->SlideDrawer();
	ember->SlideDrawer();
	const ImVec2 inset = DrawerInset();
	sceneView->inset = gameView->inset = inset;
	sceneView->taskListHeight = statusBar.DrawTaskList(inset);
	drawer->rightInset = ember->VisibleWidth();

	Scripts::gameFocused = false;
	sceneView->enabled = !wasPlaying || inspecting;
	gameView->enabled = !sceneView->enabled;
	if (focusView)
	{
		ImGui::SetNextWindowFocus();
		focusView = false;
	}
	if (gameView->enabled) gameView->Update();
	else
	{
		sceneView->gameResolution = gameView->PrepareView(GameRoom(), wasPlaying);
		sceneView->Update();
	}

	for (Window* panel : windows)
	{
		if (panel == sceneView || panel == gameView || panel == drawer || panel == ember || !panel->enabled) continue;
		if (WindowInspector* inspector = dynamic_cast<WindowInspector*>(panel))
		{
			inspector->rightInset = ember->ReservedWidth();
			inspector->DrawWorkspace(sceneView->enabled ? sceneView : nullptr, &maximizer);
			continue;
		}
		EditorWorkspace::Place(*panel);
		panel->Update();
	}
	drawer->DrawDrawer();
	if (drawer->Sliding()) statusBar.Raise();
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
		if (windows[i] == vaultWindow) vaultWindow->Load(node);
		if (windows[i] == docs) docs->Load(node);
		if (windows[i] == ember) ember->LoadSettings(node);
		if (WindowLibrary* library = dynamic_cast<WindowLibrary*>(windows[i])) library->LoadZoom(node);
		if (WindowConsole* console = dynamic_cast<WindowConsole*>(windows[i])) console->LoadFilters(node);
		if (WindowInspector* inspector = dynamic_cast<WindowInspector*>(windows[i])) inspector->LoadSettings(node);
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
		if (!node) node = save.append_child(key);
		if (!node.attribute("value")) node.append_attribute("value");
		node.attribute("value") = workspace.SavedOpen(*windows[i]);
		if (!node.attribute("tabBarHidden")) node.append_attribute("tabBarHidden");
		node.attribute("tabBarHidden") = windows[i]->tabBarHidden;
		if (windows[i] == vaultWindow) vaultWindow->Save(node);
		if (windows[i] == docs) docs->Save(node);
		if (windows[i] == ember) ember->SaveSettings(node);
		if (WindowLibrary* library = dynamic_cast<WindowLibrary*>(windows[i])) library->SaveZoom(node);
		if (WindowConsole* console = dynamic_cast<WindowConsole*>(windows[i])) console->SaveFilters(node);
		if (WindowInspector* inspector = dynamic_cast<WindowInspector*>(windows[i])) inspector->SaveSettings(node);
		if (windows[i] == eProps->codeEditor)
		{
			if (!node.attribute("showWhitespace")) node.append_attribute("showWhitespace");
			node.attribute("showWhitespace") = eProps->codeEditor->showWhitespace;
		}
	}

	pugi::xml_node picker = save.child("ObjectPicker");
	if (!picker) picker = save.append_child("ObjectPicker");
	eProps->objectPicker.SaveSettings(picker);
	EditorTheme::Save(save, eProps->colorMode);
}

#pragma endregion Save& Load of Settings
