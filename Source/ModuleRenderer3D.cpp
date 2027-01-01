#include "ModuleUI.h"
#include "Application.h"
#include "ModuleInput.h"
#include "ModuleRenderer3D.h"
#include "LiveReflections.h"
#include "ModuleScene.h"
#include "NativeWindow/NativeWindowProperties.h"
#include "ModuleCamera3D.h"

#include "Graphics.h"
#include "GameConfig.h"
#include "PlayerAPI.h"
#include "imgui.h"
#include "ImGui/imgui_impl_sdl3.h"
#include "ImGui/imgui_impl_vulkan.h"
#include "ImGuizmo/ImGuizmo.h"
#include "Gizmos/Gizmos.h"
#include "ScriptRuntime.h"

#include "ComponentCamera.h"
#include "ShaderManager.h"
#include "Renderer.h"
#include "GameObject.h"
#include "RenderTrace.h"

#pragma region RenderProperties

GraphicsPipeline ProjectGraphicsPipeline()
{
	return PlayerAPI::GetSettings().graphics.pipeline;
}

RenderProperties* RenderProperties::Instance()
{
	if (rProps == nullptr)
		rProps = new RenderProperties();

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
	const bool packaged = app->game || app->Offscreen();
	Graphics::Initialize(nativeWindowProps->window, SDL_getenv("LIGHTSTEAM_VK_VALIDATION") != nullptr, packaged, initialFrame);
	if (app->game)
	{
		rProps->vsync = app->game->vsync;
		rProps->ToggleVsync();
	}
	LOG(LOG_TYPE::ENGINE, "Vulkan %s on %s", Graphics::ApiVersion().c_str(), Graphics::DeviceName().c_str());
	ShaderManager::Init(packaged);
	return true;
}

static void DrawPlayerGizmos(Application& app, Camera& camera)
{
	if (!ImGui::GetCurrentContext())
	{
		ImGui::CreateContext();
		ImGui::GetIO().IniFilename = nullptr;
		ImGui::GetIO().ConfigInputTrickleEventQueue = false;
		Graphics::InitUI();
	}
	ImGui_ImplVulkan_NewFrame();
	if (app.Offscreen())
	{
		ImGuiIO& io = ImGui::GetIO();
		int width, height;
		PlayerAPI::ScreenSize(app, width, height);
		io.DisplaySize = {float(width), float(height)};
		io.DisplayFramebufferScale = {camera.renderer->size.x / width, camera.renderer->size.y / height};
		io.DeltaTime = Time::Instance()->frameTime;
		float x, y;
		PlayerAPI::UIPointer(app, x, y);
		io.AddMousePosEvent(x, y);
		KEY_STATE state = app.input->GetMouseButton(SDL_BUTTON_LEFT);
		io.AddMouseButtonEvent(0, state == KEY_DOWN || state == KEY_REPEAT);
	}
	else
		ImGui_ImplSDL3_NewFrame();
	ImGui::NewFrame();
	ImGuizmo::BeginFrame();

	ImVec2 size = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos({0, 0});
	ImGui::SetNextWindowSize(size);
	ImGui::Begin("##Game", nullptr,
		ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoNav);
	// Cover the whole Game target, including pixels inside ImGui's window border.
	ImGui::PushClipRect({0, 0}, size, false);
	uint64_t image = camera.renderer->GetUiTexture();
	ImGui::GetWindowDrawList()->AddImage((ImTextureID)image, {0, 0}, size, {0, 1}, {1, 0});
	if (size.x > 0 && size.y > 0)
	{
		Scripts::DrawGameGizmos(camera, 0, 0, size.x, size.y, true);
	}
	ImGui::PopClipRect();
	ImGui::End();
	ImGui::Render();
}

UpdateStatus ModuleRenderer3D::PreUpdate()
{
	if (app->game || app->Offscreen())
	{
		int w = 0, h = 0;
		if (app->game)
			SDL_GetWindowSizeInPixels(nativeWindowProps->window, &w, &h);
		else
		{
			w = int(offscreenSize.x);
			h = int(offscreenSize.y);
		}
		if (w < 1 || h < 1)
			PlayerAPI::ScreenSize(*app, w, h);
		if (!cProps->Bind(app->scene->generation, {float(w), float(h)}))
		{
			cProps->gameView.ResizeTarget({float(w), float(h)});
		}
	}
	frame = Graphics::BeginFrame();
	if (frame.Recording())
		app->ui->renderer.Begin();
	if (!app->editor && cProps->boundToken && Scripts::HasGameGizmos() && (frame.Recording() || ImGui::GetCurrentContext()))
	{
		DrawPlayerGizmos(*app, cProps->gameView);
	}
	return UPDATE_CONTINUE;
}

void GameCameras::Collect(GameObject* node, CameraProperties* bound)
{
	if (!node || !node->active)
		return;
	ComponentCamera* c = node->GetComponent<ComponentCamera>(CAMERA);
	if (c && c->ActiveInScene())
	{
		c->SyncTransform();
		if (c->camera.options.mode == CameraOptions::Mode::Texture)
		{
			feeds.push_back(&c->camera);
		}
		else if (bound ? c->token == bound->boundToken : c->isMainCamera)
		{
			primary = bound ? &bound->gameView : &c->camera;
			screen.push_back(primary);
		}
		else if (c->camera.options.mode == CameraOptions::Mode::Always)
		{
			if (!primary)
				primary = &c->camera;
			screen.push_back(&c->camera);
		}
	}
	for (GameObject* child : node->children)
		Collect(child, bound);
}

UpdateStatus ModuleRenderer3D::PostUpdate()
{
	scene.Clear();
	SceneProperties* props = SceneProperties::Instance();
	if (frame.Recording())
		Renderer::Collect(props->root, scene, props->hidden);
	if (frame.Recording())
	{
		Renderer* screenRenderer = cProps->gameView.renderer;
		float2 size = screenRenderer ? screenRenderer->size : float2(1920, 1080);
		app->ui->Frame(props->root, int(size.x), int(size.y), cProps->gameView);
	}
	if (app->editor)
		cProps->editorCamera.renderer->Render(false, true, scene, app->ui);
	if (frame.Recording() && props->hidden)
	{
		Renderer::Collect(props->root, scene);
	}
	Graphics::Handle target = 0;
	if (frame.Recording())
	{
		RenderTrace::Scope timing{"game"};
		GameCameras cameras;
		const bool valid = cProps->Bound(app->scene->generation);
		for (ComponentCamera* c : cProps->gameCameras)
			c->camera.stats.rendered = false;
		cameras.Collect(props->root, cProps);
		Renderer::RenderFeeds(cameras.feeds, scene, Graphics::FrameCount() + 1, app->ui);
		if (Renderer* renderer = cProps->gameView.renderer)
		{
			target = renderer->GetTexture();
			const int width = int(renderer->size.x), height = int(renderer->size.y);
			Graphics::BeginTarget(target);
			Renderer::DrawStack(cameras.screen, width, height, scene);
			if (valid)
			{
				Camera& main = cProps->gameView;
				Camera presented;
				CameraRect area = main.Presented(presented, width, height);
				Graphics::Viewport(area.x, area.y, area.width, area.height, nullptr, false);
				Graphics::SetView(Renderer::DescribeView(presented, {float(area.width), float(area.height)}, scene));
				Gizmos::Render(true);
				for (ComponentCamera* c : cProps->gameCameras)
					if (c->token == cProps->boundToken)
						c->camera.stats = main.stats;
			}
			else
				Gizmos::Detail::ClearGeometry(true);
			app->ui->Draw(width, height, cProps->gameView);
			Graphics::EndTarget();
		}
		else
			Gizmos::Detail::ClearGeometry(true);
	}
	if (!frame.Recording())
	{
		Gizmos::Detail::ClearGeometry(false);
		Gizmos::Detail::ClearGeometry(true);
	}
	scene.Clear();
	const bool compose = app->editor || (cProps->boundToken && ImGui::GetCurrentContext() && Scripts::HasGameGizmos());
	if (frame.Recording())
		LiveReflections::RetireInactive();
	Graphics::Present(frame, compose ? ImGui::GetDrawData() : nullptr, target);
	if (afterPresent)
		afterPresent();
	return UPDATE_CONTINUE;
}

// Called before quitting
bool ModuleRenderer3D::CleanUp()
{
	if (!app->editor && ImGui::GetCurrentContext())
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

	rProps->ToggleVsync();
}

void ModuleRenderer3D::SaveSettingsData(pugi::xml_node& save)
{
	save.child("Vsync").attribute("value") = rProps->vsync;
	save.remove_child("Wireframe");
}

#pragma endregion Save& Load of Settings
