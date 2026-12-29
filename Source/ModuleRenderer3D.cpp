#include "ModuleUI.h"
#include "Application.h"
#include "ModuleRenderer3D.h"
#include "LiveReflections.h"
#include "ModuleScene.h"
#include "NativeWindow/NativeWindowProperties.h"
#include "ModuleCamera3D.h"

#include "Graphics.h"
#include "FrameBuffer.h"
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
	if (frame.Recording())
		app->ui->renderer.Begin();
	if (app->game && cProps->boundToken && Scripts::HasGameGizmos() && (frame.Recording() || ImGui::GetCurrentContext()))
	{
		DrawPlayerGizmos(cProps->gameView);
	}
	return UPDATE_CONTINUE;
}

static void CollectCameras(GameObject* node, CameraProperties& views, bool valid,
	std::vector<Camera*>& screen, std::vector<Camera*>& feeds)
{
	if (!node || !node->active) return;
	auto* c = node->GetComponent<ComponentCamera>(CAMERA);
	if (c && c->ActiveInScene())
	{
		c->SyncTransform();
		if (c->token == views.boundToken && valid) screen.push_back(&views.gameView);
		else if (c->camera.options.mode == CameraOptions::Mode::Always) screen.push_back(&c->camera);
		else if (c->camera.options.mode == CameraOptions::Mode::Texture) feeds.push_back(&c->camera);
	}
	for (auto* child : node->children) CollectCameras(child, views, valid, screen, feeds);
}

UpdateStatus ModuleRenderer3D::PostUpdate()
{
	scene.Clear();
	auto* props = SceneProperties::Instance();
	if (frame.Recording()) Renderer::Collect(props->root, scene, props->hidden);
	if (frame.Recording())
	{
		auto* screenRenderer = cProps->gameView.renderer;
		auto size = screenRenderer ? screenRenderer->size : float2(1920, 1080);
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
		std::vector<Camera*> screen, feeds;
		const bool valid = cProps->Bound(app->scene->generation);
		for (auto* c : cProps->gameCameras) c->camera.stats.rendered = false;
		CollectCameras(props->root, *cProps, valid, screen, feeds);
		Renderer::RenderFeeds(feeds, scene, Graphics::FrameCount() + 1, app->ui);
		if (auto* renderer = cProps->gameView.renderer)
		{
			target = renderer->GetFrameBufffer()->GetTexture();
			const int width = int(renderer->size.x), height = int(renderer->size.y);
			Graphics::BeginTarget(target);
			Renderer::DrawStack(screen, width, height, scene);
			if (valid)
			{
				auto& main = cProps->gameView;
				Camera presented;
				auto area = main.Presented(presented, width, height);
				Graphics::Viewport(area.x, area.y, area.width, area.height, nullptr, false);
				Graphics::SetView(Renderer::DescribeView(presented, {float(area.width), float(area.height)}, scene));
				Gizmos::Render(true);
				for (auto* c : cProps->gameCameras)
					if (c->token == cProps->boundToken) c->camera.stats = main.stats;
			}
			else Gizmos::Detail::ClearGeometry(true);
			app->ui->Draw(width, height, cProps->gameView);
			Graphics::EndTarget();
		}
		else Gizmos::Detail::ClearGeometry(true);
	}
	if (!frame.Recording())
	{
		Gizmos::Detail::ClearGeometry(false);
		Gizmos::Detail::ClearGeometry(true);
	}
	scene.Clear();
	const bool compose = app->editor || (cProps->boundToken && ImGui::GetCurrentContext() && Scripts::HasGameGizmos());
	if (frame.Recording()) LiveReflections::RetireInactive();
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

	rProps->ToggleVsync();
}

void ModuleRenderer3D::SaveSettingsData(pugi::xml_node& save)
{
	save.child("Vsync").attribute("value") = rProps->vsync;
	save.remove_child("Wireframe");
}

#pragma endregion Save& Load of Settings
