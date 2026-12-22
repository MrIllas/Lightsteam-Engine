#include "Application.h"
#include "ModuleRenderer3D.h"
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

RenderProperties::RenderProperties()
{
	worldLight = new Light();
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

void RenderProperties::ToggleVsync() { Graphics::setVsync(vsync); }

RenderProperties* RenderProperties::rProps = nullptr;

#pragma endregion Render Properties Singleton Struct

ModuleRenderer3D::ModuleRenderer3D(Application* app, bool start_enabled) : Module(app, start_enabled)
{
	name = "Renderer3D";
}

// Destructor
ModuleRenderer3D::~ModuleRenderer3D()
{}

// Called before render is available
bool ModuleRenderer3D::Init()
{
    nativeWindowProps = NativeWindowProperties::Instance();
    rProps = RenderProperties::Instance();
    cProps = CameraProperties::Instance();
    Graphics::initialize(nativeWindowProps->window, SDL_getenv("LIGHTSTEAM_VK_VALIDATION") != nullptr, App->game != nullptr);
    if (App->game) {
        rProps->depthTest = rProps->cullFace = rProps->lighting = rProps->colorMaterial = rProps->texture2D = true;
        rProps->vsync = App->game->vsync;
        rProps->ToggleVsync();
    }
    LOG(LOG_TYPE::ENGINE, "Vulkan %s on %s", Graphics::apiVersion().c_str(), Graphics::deviceName().c_str());
    ShaderManager::Init(App->game != nullptr);
    return true;
}

static void DrawPlayerGizmos(Camera& camera)
{
    if (!ImGui::GetCurrentContext()) {
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui::GetIO().ConfigInputTrickleEventQueue = false;
        Graphics::initUI();
        Gizmos::InitPlayer();
    }
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    ImGuizmo::BeginFrame();

    auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize(size);
    ImGui::Begin("##Game", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
    auto image = camera.renderer->GetFrameBufffer()->GetTextureBuffer();
    ImGui::GetWindowDrawList()->AddImage((ImTextureID)image, {0,0}, size, {0,1}, {1,0});
    if (size.x > 0 && size.y > 0)
        Scripts::drawGameGizmos(camera, 0, 0, size.x, size.y, true);
    ImGui::End();
    ImGui::Render();
}

UpdateStatus ModuleRenderer3D::PreUpdate()
{
    if (App->game) {
        if (size_t(cProps->mainCameraId) >= cProps->gameCameras.size())
            throw std::runtime_error("Scene needs an active game camera.");
        auto main = cProps->gameCameras[cProps->mainCameraId];
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(nativeWindowProps->window, &w, &h);
        if (w < 1 || h < 1) { w = App->game->width; h = App->game->height; }
        main->camera.ResizeTarget({float(w), float(h)});
        main->Update(); // Update the frustum before mesh culling, even if the camera is last.
    }
    if (App->editor && size_t(cProps->mainCameraId)<cProps->gameCameras.size())
        cProps->gameCameras[cProps->mainCameraId]->SyncTransform();
    Graphics::beginFrame();
    if (App->game && Scripts::hasGameGizmos())
        DrawPlayerGizmos(cProps->gameCameras[cProps->mainCameraId]->camera);
    return UPDATE_CONTINUE;
}

UpdateStatus ModuleRenderer3D::PostUpdate()
{
    if (App->editor) cProps->editorCamera.renderer->Render(false);
    Graphics::Handle target = 0;
    if (size_t(cProps->mainCameraId) < cProps->gameCameras.size()) {
        if (auto renderer = cProps->gameCameras[cProps->mainCameraId]->camera.renderer) {
            renderer->Render();
            target = renderer->GetFrameBufffer()->texture();
        }
    }
    Graphics::present(App->editor || Scripts::hasGameGizmos() ? ImGui::GetDrawData() : nullptr, target);
    if (afterPresent) afterPresent();
	return UPDATE_CONTINUE;
}

// Called before quitting
bool ModuleRenderer3D::CleanUp()
{
    if (App->game && ImGui::GetCurrentContext()) {
        Gizmos::Shutdown();
        Graphics::shutdownUI();
        ImGui::DestroyContext();
    }
	//Render Properties Struct singleton
	RELEASE(rProps->worldLight);
	RenderProperties::Delete();

	LOG(LOG_TYPE::ENGINE, "Destroying 3D Renderer");
	return true;
}

void ModuleRenderer3D::OnResize(int, int)
{
    Graphics::resize();
}

#pragma region Save/Load Settings

void ModuleRenderer3D::LoadSettingsData(pugi::xml_node& load)
{
	rProps->vsync = load.child("Vsync").attribute("value").as_bool();
	rProps->wireframe = load.child("Wireframe").attribute("value").as_bool();
	rProps->depthTest = load.child("DepthTest").attribute("value").as_bool();
	rProps->cullFace = load.child("CullFace").attribute("value").as_bool();
	rProps->lighting = load.child("Lighting").attribute("value").as_bool();
	rProps->fog = load.child("Fog").attribute("value").as_bool();
	rProps->colorMaterial = load.child("ColorMaterial").attribute("value").as_bool();
	rProps->texture2D = load.child("Texture2D").attribute("value").as_bool();

	rProps->ToggleVsync();

}

void ModuleRenderer3D::SaveSettingsData(pugi::xml_node& save)
{
	save.child("Vsync").attribute("value") = rProps->vsync;
	save.child("Wireframe").attribute("value") = rProps->wireframe;
	save.child("Fog").attribute("value") = rProps->fog;
	save.child("DepthTest").attribute("value") = rProps->depthTest;
	save.child("CullFace").attribute("value") = rProps->cullFace;
	save.child("Lighting").attribute("value") = rProps->lighting;
	save.child("ColorMaterial").attribute("value") = rProps->colorMaterial;
	save.child("Texture2D").attribute("value") = rProps->texture2D;
}

#pragma endregion Save & Load of Settings
