#define IMGUI_DEFINE_MATH_OPERATORS
#include "ModuleEditor.h"

#include "Application.h"
#include "NativeWindow/NativeWindowProperties.h"
#include "ModuleResources.h"
#include "MeshImporter.h"

#include "Window.h"
#include "WindowAbout.h"
#include "WindowConfiguration.h"
#include "WindowConsole.h"
#include "WindowScene.h"
#include "WindowGame.h"
#include "WindowHierarchy.h"
#include "WindowInspector.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"

#include "GameTime.h"

#include "ImGui/imgui_impl_sdl3.h"
#include "Graphics.h"
#include "imgui_impl_vulkan.h"
#include "ImGui/imgui_internal.h"
#include "ImGuizmo/ImGuizmo.h"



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

void EditorProperties::SwitchColorMode() { 
	switch (colorMode)
	{
		case COLORMODE::LightMode: ImGui::StyleColorsLight(); break;
		case COLORMODE::DarkMode: ImGui::StyleColorsDark(); break;
		case COLORMODE::ClassicMode: ImGui::StyleColorsClassic(); break;
	}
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
	MeshImporter::Init();
	App->resources->importModel = MeshImporter::ImportToLibrary;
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
	buildWindow.init();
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
	eProps->codeEditor = new WindowCodeEditor(*App);
	windows.emplace_back(eProps->codeEditor);
		//Always last on this order
	windows.emplace_back(new WindowAbout());

	//START Standard windows
	for (int i = 0; i < windows.size(); ++i)
	{
		windows[i]->Start();
	}

	Graphics::initUI();

	return true;
}

bool ModuleEditor::CleanUp()
{
	MeshImporter::CleanUp();
	App->canQuit = nullptr;
	Graphics::shutdownUI();
	ImGui::DestroyContext();

	//Clean Windows
	for (int i = 0; i < windows.size(); ++i)
	{
		RELEASE(windows[i]);
	}

	eProps->codeEditor = nullptr;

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

	// Script builds, disk changes and exit prompts also run with Code Editor hidden.
	eProps->codeEditor->PollProject();

	//Menus
	MainMenuBar();
	SubMenuBar();
	Scripts::gameFocused=false;
	UpdateWindows();
	eProps->codeEditor->Dialogs();
	buildWindow.draw(*App->scene);

	//Demo
	//ImGui::ShowDemoWindow();

	EndRender();
}

#pragma region EditorRender
void ModuleEditor::BeginRender()
{
	ImGui_ImplVulkan_NewFrame();
	ImGui_ImplSDL3_NewFrame();
	ScriptUI::testInput();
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
			buildWindow.fileMenu(*App->scene);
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
				if (ScriptUI::control(Authoring::Control::Play)) {
					windows[windowGameCount]->enabled = true;
					ImGui::SetWindowFocus(windows[windowGameCount]->name.c_str());
				}
			}
		}
		else
		{
			if (ImGui::Button("Stop##Toolbar1", btnSize))
			{
				ScriptUI::control(Authoring::Control::Stop);
			}
		}
		
		ImGui::SameLine();

		ImGui::BeginDisabled(GameTime::IsStopped());
		if (GameTime::IsPaused())
		{
			if (ImGui::Button("Unpause##Toolbar1", btnSize))
			{
				ScriptUI::control(Authoring::Control::Resume);
			}	
		}
		else
		{
			if (ImGui::Button("Pause##Toolbar1", btnSize))
			{
				ScriptUI::control(Authoring::Control::Pause);
			}
		}
		
		ImGui::SameLine();

		ImGui::BeginDisabled(!GameTime::IsPaused());
		if (ImGui::Button("Tick##Toolbar1", btnSize))
		{
			ScriptUI::control(Authoring::Control::Tick);
		}
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		ImGui::SameLine();
		auto status=Authoring::project().status();
		ImGui::TextDisabled("C#  %s",status.value("state","").c_str());

		ImGui::End();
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

}
#pragma endregion Gui Elements of the editor

#pragma region Save/Load Settings

void ModuleEditor::LoadSettingsData(pugi::xml_node& load)
{
	for (int i = 0; i < windows.size(); ++i)
	{
		windows[i]->enabled = load.child(windows[i]->SettingsKey()).attribute("value").as_bool();
	}

	//Editor Properties
	eProps->codeEditor->showWhitespace = load.child(eProps->codeEditor->SettingsKey()).attribute("showWhitespace").as_bool(true);
	eProps->colorMode = (COLORMODE) load.child("ColorMode").attribute("value").as_int();
	eProps->SwitchColorMode();
}

void ModuleEditor::SaveSettingsData(pugi::xml_node& save)
{
	for (int i = 0; i < windows.size(); ++i)
	{
		auto node = save.child(windows[i]->SettingsKey());
		if (!node) node = save.append_child(windows[i]->SettingsKey());
		if (!node.attribute("value")) node.append_attribute("value");
		node.attribute("value") = windows[i]->enabled;
		if (windows[i] == eProps->codeEditor)
		{
			if (!node.attribute("showWhitespace")) node.append_attribute("showWhitespace");
			node.attribute("showWhitespace") = eProps->codeEditor->showWhitespace;
		}
	}

	save.child("ColorMode").attribute("value") = (int)eProps->colorMode;
}

#pragma endregion Save & Load of Settings
