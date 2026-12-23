#include "Application.h"
#include "ModuleRenderer3D.h"
#include "ModuleScene.h"
#include "NativeWindow/NativeWindowProperties.h"
#include "ModuleCamera3D.h"

#include "Graphics.h"
#include "FrameBuffer.h"
#include "GameConfig.h"
#include "imgui.h"
#include "ImGui/imgui_impl_sdl3.h"
#include "ImGui/imgui_impl_vulkan.h"
#include "ImGuizmo/ImGuizmo.h"
#include "Gizmos/Gizmos.h"
#include "ScriptRuntime.h"

#include "ComponentCamera.h"
#include "ShaderManager.h"
#include "Renderer.h"

#pragma region RenderProperties

RenderProperties* RenderProperties::Instance()
{
	if (rProps == nullptr) rProps = new RenderProperties();

	return rProps;
}

void RenderProperties::Delete()
{
	if (rProps != nullptr)
	{
		RELEASE(rProps);
	}
}

void RenderProperties::ToggleVsync()
{
	Graphics::SetVsync(vsync);
}

RenderProperties* RenderProperties::rProps = nullptr;

#pragma endregion Render Properties Singleton Struct

ModuleRenderer3D::ModuleRenderer3D(Application* app, bool startEnabled) : Module(app, startEnabled)
{
	name = "Renderer3D";
}

// Destructor
ModuleRenderer3D::~ModuleRenderer3D()
{
}

// Called before render is available
bool ModuleRenderer3D::Init()
{
	nativeWindowProps = NativeWindowProperties::Instance();
	rProps = RenderProperties::Instance();
	cProps = CameraProperties::Instance();
	Graphics::Initialize(nativeWindowProps->window, SDL_getenv("LIGHTSTEAM_VK_VALIDATION") != nullptr, app->game != nullptr);
	if (app->game)
	{
		rProps->vsync = app->game->vsync;
		rProps->ToggleVsync();
	}
	LOG(LOG_TYPE::ENGINE, "Vulkan %s on %s", Graphics::ApiVersion().c_str(), Graphics::DeviceName().c_str());
	ShaderManager::Init(app->game != nullptr);
	return true;
}

static void DrawPlayerGizmos(Camera& camera)
{
	if (!ImGui::GetCurrentContext())
	{
		ImGui::CreateContext();
		ImGui::GetIO().IniFilename = nullptr;
		ImGui::GetIO().ConfigInputTrickleEventQueue = false;
		Graphics::InitUI();
	}
	ImGui_ImplVulkan_NewFrame();
	ImGui_ImplSDL3_NewFrame();
	ImGui::NewFrame();
	ImGuizmo::BeginFrame();

	auto size = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos({0, 0});
	ImGui::SetNextWindowSize(size);
	ImGui::Begin("##Game", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
	auto image = camera.renderer->GetFrameBufffer()->GetTextureBuffer();
	ImGui::GetWindowDrawList()->AddImage((ImTextureID)image, {0, 0}, size, {0, 1}, {1, 0});
	if (size.x > 0 && size.y > 0)
	{
		Scripts::DrawGameGizmos(camera, 0, 0, size.x, size.y, true);
	}
	ImGui::End();
	ImGui::Render();
}

UpdateStatus ModuleRenderer3D::PreUpdate()
{
	if (app->game)
	{
		int w = 0, h = 0;
		SDL_GetWindowSizeInPixels(nativeWindowProps->window, &w, &h);
		if (w < 1 || h < 1)
		{
			w = app->game->width;
			h = app->game->height;
		}
		if (!cProps->Bind(app->scene->generation, {float(w), float(h)}))
		{
			cProps->gameView.ResizeTarget({float(w), float(h)});
		}
	}
	frame = Graphics::BeginFrame();
	if (app->game && cProps->boundToken && Scripts::HasGameGizmos() && (frame.Recording() || ImGui::GetCurrentContext()))
	{
		DrawPlayerGizmos(cProps->gameView);
	}
	return UPDATE_CONTINUE;
}

UpdateStatus ModuleRenderer3D::PostUpdate()
{
	scene.Clear();
	auto* props = SceneProperties::Instance();
	if (frame.Recording()) Renderer::Collect(props->root, scene, props->hidden);
	if (app->editor) cProps->editorCamera.renderer->Render(false, true, scene);
	if (frame.Recording() && props->hidden && cProps->gameView.renderer)
	{
		Renderer::Collect(props->root, scene);
	}
	Graphics::Handle target = 0;
	if (auto* renderer = cProps->gameView.renderer)
	{
		const bool valid = cProps->Bound(app->scene->generation);
		if (!valid)
		{
			if (cProps->boundToken) LOG(LOG_TYPE::ATTENTION, "Game camera unavailable after view binding");
			Gizmos::Detail::ClearGeometry(true);
		}
		renderer->Render(true, valid, scene);
		target = renderer->GetFrameBufffer()->GetTexture();
	}
	if (!frame.Recording())
	{
		Gizmos::Detail::ClearGeometry(false);
		Gizmos::Detail::ClearGeometry(true);
	}
	scene.Clear();
	const bool compose = app->editor || (cProps->boundToken && ImGui::GetCurrentContext() && Scripts::HasGameGizmos());
	Graphics::Present(frame, compose ? ImGui::GetDrawData() : nullptr, target);
	if (frame.Recording() && afterPresent) afterPresent();
	return UPDATE_CONTINUE;
}

// Called before quitting
bool ModuleRenderer3D::CleanUp()
{
	if (app->game && ImGui::GetCurrentContext())
	{
		Gizmos::Shutdown();
		Graphics::ShutdownUI();
		ImGui::DestroyContext();
	}
	// Render Properties Struct singleton
	RenderProperties::Delete();

	LOG(LOG_TYPE::ENGINE, "Destroying 3D Renderer");
	return true;
}

void ModuleRenderer3D::OnResize(int, int)
{
	Graphics::Resize();
}

#pragma region Save/Load Settings

void ModuleRenderer3D::LoadSettingsData(pugi::xml_node& load)
{
	rProps->vsync = load.child("Vsync").attribute("value").as_bool();
	rProps->wireframe = load.child("Wireframe").attribute("value").as_bool();

	rProps->ToggleVsync();
}

void ModuleRenderer3D::SaveSettingsData(pugi::xml_node& save)
{
	save.child("Vsync").attribute("value") = rProps->vsync;
	save.child("Wireframe").attribute("value") = rProps->wireframe;
}

#pragma endregion Save& Load of Settings
