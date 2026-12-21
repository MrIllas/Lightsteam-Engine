#define IMGUI_DEFINE_MATH_OPERATORS
#include "ModuleEditor.h"

#include "Application.h"
#include "NativeWindow/NativeWindowProperties.h"
#include "ModuleRenderer3D.h"
#include "ModuleInput.h"
#include "ModuleScene.h"

#include "Window.h"
#include "WindowAbout.h"
#include "WindowConfiguration.h"
#include "WindowConsole.h"
#include "WindowScene.h"
#include "WindowGame.h"
#include "WindowHierarchy.h"
#include "WindowInspector.h"
#include "WindowLibrary.h"
#include "WindowShaderText.h"

#include "GameTime.h"

#include "ImGuiFileDialog/ImGuiFileDialog.h"
#include "ImGui/imgui_impl_sdl3.h"
#include "ImGui/imgui_impl_opengl3.h"
#include "ImGui/imgui_internal.h"
#include "ImGuizmo/ImGuizmo.h"



#pragma region EditorProperties
EditorProperties::EditorProperties()
{
	requestShaderTextUuid = "NULL";
}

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

void EditorProperties::SwitchColorMode() { 
	switch (colorMode)
	{
		case COLORMODE::LightMode: ImGui::StyleColorsLight(); break;
		case COLORMODE::DarkMode: ImGui::StyleColorsDark(); break;
		case COLORMODE::ClassicMode: ImGui::StyleColorsClassic(); break;
	}
}

void EditorProperties::RequestShaderTextSwitch(std::string shaderResourceUuid)
{
	requestShaderTextSwitch = true;
	requestShaderTextUuid = shaderResourceUuid;
}

void EditorProperties::ForceClose()
{
	requestShaderTextSwitch = true;
}

EditorProperties* EditorProperties::instance = nullptr;

#pragma endregion Editor Properties Singleton Struct

ModuleEditor::ModuleEditor(Application* app, bool start_enabled) : Module(app, start_enabled)
{
	name = "Editor";
	eProps = EditorProperties::Instance();
}

ModuleEditor::~ModuleEditor()
{
}

bool ModuleEditor::Init()
{
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	LOG(LOG_TYPE::ENGINE, "INIT: ImGui.")
	
	//Flags
	ImGuiIO& io = ImGui::GetIO(); (void)io;
	io.WantCaptureMouse = true;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;       // Enable Keyboard Controls
	//io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;      // Enable Gamepad Controls
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;           // Enable Docking
	io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;         // Enable Multi-Viewport / Platform Windows

	// When viewports are enabled we tweak WindowRounding/WindowBg so platform windows can look identical to regular ones.
	ImGuiStyle& style = ImGui::GetStyle();
	if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
	{
		style.WindowRounding = 0.0f;
		style.Colors[ImGuiCol_WindowBg].w = 1.0f;
	}



	return true;
}

bool ModuleEditor::Start()
{
	windowViewPoolOff = 1;

	//Create Windows
	windows.emplace_back(new WindowConfiguration());
	windows.emplace_back(new WindowConsole());
	windows.emplace_back(new WindowScene());
	windows.emplace_back(new WindowGame());
	windowGameCount = windows.size() - 1;
	windows.emplace_back(new WindowHierarchy());
	windows.emplace_back(new WindowInspector());
	windows.emplace_back(new WindowLibrary());
		//Always last on this order
	windows.emplace_back(new WindowAbout());

	//START Standard windows
	for (int i = 0; i < windows.size(); ++i)
	{
		windows[i]->Start();
	}

	//Start Special windows
	windowShaderText = new WindowShaderText();
	windowShaderText->Start();

	//
	ImGui_ImplSDL3_InitForOpenGL(NativeWindowProperties::Instance()->window, App->renderer3D->GetGLContext());
	ImGui_ImplOpenGL3_Init();

	return true;
}

bool ModuleEditor::CleanUp()
{
	ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplSDL3_Shutdown();
	ImGui::DestroyContext();

	//Clean Windows
	for (int i = 0; i < windows.size(); ++i)
	{
		RELEASE(windows[i]);
	}

	RELEASE(windowShaderText);

	//Delete Editor Properties
	eProps->Delete();

return true;
}

UpdateStatus ModuleEditor::Update()
{
	DrawEditorGui();

	return UPDATE_CONTINUE;

}
UpdateStatus ModuleEditor::PostUpdate()
{
	//DrawEditorGui();

	return UPDATE_CONTINUE;
}

void ModuleEditor::DrawEditorGui()
{
	BeginRender();

	//Menus
	MainMenuBar();
	SubMenuBar();
	RequestSwitchHandler();
	UpdateWindows();
	FileDialogMenu();

	//Demo
	//ImGui::ShowDemoWindow();

	EndRender();
}

#pragma region EditorRender
void ModuleEditor::BeginRender()
{
	ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplSDL3_NewFrame();
	ImGui::NewFrame();
	ImGuizmo::BeginFrame();

	ImGui::DockSpaceOverViewport();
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
	ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

	ImGuiIO& io = ImGui::GetIO(); (void)io;
	if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
	{
		SDL_Window* backup_current_window = SDL_GL_GetCurrentWindow();
		SDL_GLContext backup_current_context = SDL_GL_GetCurrentContext();
		ImGui::UpdatePlatformWindows();
		ImGui::RenderPlatformWindowsDefault();
		SDL_GL_MakeCurrent(backup_current_window, backup_current_context);
	}
}
#pragma endregion Imgui Render methods

#pragma region GUI
void ModuleEditor::MainMenuBar()
{
	if (ImGui::BeginMainMenuBar())
	{
		//FILE
		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("New Scene"))
			{
				App->scene->NewScene();
			}

			if (ImGui::MenuItem("Save Scene"))
			{
				App->scene->SaveScene();
			}

			if (ImGui::MenuItem("Load Scene"))
			{
				//ImGuiFileDialog::OpenModal
				ImGuiFileDialogFlags flags = ImGuiFileDialogFlags_DisableCreateDirectoryButton;
				flags |= ImGuiFileDialogFlags_DontShowHiddenFiles;
				flags |= ImGuiFileDialogFlags_ReadOnlyFileNameField;
				IGFD::FileDialogConfig config;
				config.flags = flags;
				ImGuiFileDialog::Instance()->OpenDialog("ChooseSceneFile", "Choose a scene file", ".sc", config);
			}

			if (ImGui::MenuItem("Exit", "ALT+F4"))
			{
				App->StopEngine();
			}
			ImGui::EndMenu();
		}

		//VIEW
		if (ImGui::BeginMenu("View"))
		{

			for (int i = 0; i < (windows.size() - windowViewPoolOff); ++i)
			{
				if (ImGui::MenuItem(windows[i]->name.c_str(), NULL, &windows[i]->enabled))
				{
					LOG(LOG_TYPE::ENGINE, "%s '%s'", windows[i]->name.c_str(), windows[i]->enabled ? "OPENED" : "CLOSED");
				}
			}
			ImGui::EndMenu();
		}

		//HELP
		if (ImGui::BeginMenu("Help"))
		{
			if (ImGui::MenuItem("Visit Github", ""))
			{
				ShellExecute(0, 0, "https://github.com/MrIllas/Lightsteam-Engine", 0, 0, SW_SHOW);
			}

			if (ImGui::MenuItem(windows[windows.size()-1]->name.c_str(), NULL, &windows[windows.size()-1]->enabled))
			{
				LOG(LOG_TYPE::ENGINE, "%s '%s'", windows[windows.size() - 1]->name.c_str(), windows[windows.size() - 1]->enabled ? "OPENED" : "CLOSED");
			}

			ImGui::EndMenu();
		}

		ImGui::EndMainMenuBar();
	}
}

void ModuleEditor::SubMenuBar()
{
	ImGuiViewport* viewport = ImGui::GetMainViewport();
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar;
	if (ImGui::BeginViewportSideBar("##Toolbar1", viewport, ImGuiDir_Up, ImGui::GetFrameHeight() * 1.5, flags))
	{
		ImVec2 btnSize = { 80, 25 };
		ImGui::SetCursorPos(ImVec2(ImGui::GetContentRegionAvail().x / 2 - (btnSize.x*1.5), 4));

		if (GameTime::IsStopped())
		{
			if (ImGui::Button("Play##Toolbar1", btnSize))
			{
				GameTime::Play();
				windows[windowGameCount]->enabled = true;
				ImGui::SetWindowFocus(windows[windowGameCount]->name.c_str());
			}
		}
		else
		{
			if (ImGui::Button("Stop##Toolbar1", btnSize))
			{
				GameTime::Stop();
			}
		}
		
		ImGui::SameLine();

		if (GameTime::IsPaused())
		{
			if (ImGui::Button("Unpause##Toolbar1", btnSize))
			{
				GameTime::Unpause();
			}	
		}
		else
		{
			if (ImGui::Button("Pause##Toolbar1", btnSize))
			{
				GameTime::Pause();
			}
		}
		
		ImGui::SameLine();

		if (ImGui::Button("Tick##Toolbar1", btnSize))
		{
			GameTime::Tick(Time::Instance()->frameTime);
		}

		ImGui::End();
	}
}

void ModuleEditor::FileDialogMenu()
{
	std::string filePath = "Library/Scenes/";
	
	
	//Display
	if (ImGuiFileDialog::Instance()->Display("ChooseSceneFile", 32, ImVec2({400, 400})))
	{
		//On ok.
		if (ImGuiFileDialog::Instance()->IsOk())
		{
			filePath += ImGuiFileDialog::Instance()->GetCurrentFileName();
			

			App->scene->LoadScene(filePath);
		}

		ImGuiFileDialog::Instance()->Close();
	}

}

void ModuleEditor::RequestSwitchHandler()
{
	if (eProps->GetShaderTextRequest())
	{
		windowShaderText->enabled = !windowShaderText->enabled;

		if (windowShaderText->enabled) windowShaderText->SetResource(eProps->GetShaderTextRequestUuid());
	}
}

void ModuleEditor::UpdateWindows()
{
	//Main acces Windows
	for (int i = 0; i < windows.size(); ++i)
	{
		if (windows[i]->enabled)
		{
			windows[i]->Update();
		}
	}

	//Special Windows
	if (windowShaderText->enabled)
	{
		windowShaderText->Update();
	}
}
#pragma endregion Gui Elements of the editor

#pragma region Save/Load Settings

void ModuleEditor::LoadSettingsData(pugi::xml_node& load)
{
	for (int i = 0; i < windows.size(); ++i)
	{
		windows[i]->enabled = load.child(windows[i]->name.c_str()).attribute("value").as_bool();
	}

	//Editor Properties
	eProps->colorMode = (COLORMODE) load.child("ColorMode").attribute("value").as_int();
	eProps->SwitchColorMode();
}

void ModuleEditor::SaveSettingsData(pugi::xml_node& save)
{
	for (int i = 0; i < windows.size(); ++i)
	{
		save.child(windows[i]->name.c_str()).attribute("value") = windows[i]->enabled;
	}

	save.child("ColorMode").attribute("value") = (int)eProps->colorMode;
}

#pragma endregion Save & Load of Settings