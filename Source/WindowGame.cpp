#include "ModuleUI.h"
#include "WindowGame.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "Application.h"
#include "GameTime.h"
#include "ScriptRuntime.h"
#include "PlayerAPI.h"
#include <algorithm>
#include <memory>
#include <stdint.h>

#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "Renderer.h"

WindowGame::WindowGame(Application& app, bool enabled) : Window(enabled), app(app)
{
	name = "Game";

	windowSize = {0, 0};
}

WindowGame::~WindowGame()
{
}

bool WindowGame::Backdrop() const
{
	return true;
}

void WindowGame::Start()
{
	camInstance = CameraProperties::Instance();
}

namespace
{
	// Aspect ratios come first, then the resolutions and the custom one.
	constexpr const char* modes[] = {
		"Free Aspect", "16:9", "16:10", "21:9", "32:9", "4:3", "9:16", "1280 x 720", "1920 x 1080", "2560 x 1440", "3840 x 2160", "Custom"};
	const float2 choices[] = {
		{0, 0}, {16, 9}, {16, 10}, {21, 9}, {32, 9}, {4, 3}, {9, 16}, {1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
	constexpr int firstResolution = 7, customResolution = IM_ARRAYSIZE(modes) - 1;
}

void WindowGame::DrawSettings()
{
	ImGui::SetNextItemWidth(142);
	ImGui::Combo("##Aspect", &preset, modes, IM_ARRAYSIZE(modes));
	ImGui::SameLine();
	UI::Statistics& stats = app.ui->renderer.previous;
	ImGui::TextDisabled("%zu UI / %zu batches", stats.elements, stats.batches);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Layout %.2f ms  Draw %.2f ms  CPU layers %zu  GPU composites %zu  Cache %.1f MiB", stats.layoutMs, stats.drawMs,
			stats.cpuLayers, stats.gpuComposites, stats.cacheBytes / 1048576.);
	if (preset == customResolution)
	{
		ImGui::SameLine();
		ImGui::SetNextItemWidth(162);
		ImGui::InputInt2("##Resolution", custom);
		for (int& dim : custom)
			dim = std::clamp(dim, 1, 8192);
	}
	GameObject* root = SceneProperties::Instance()->root;
	if (root && GameTime::IsStopped() && !app.scene->Locked())
	{
		ImGui::SeparatorText("Game cameras");
		CameraActions(*root);
	}
}

void WindowGame::DrawSettingsPopup()
{
	constexpr const char* title = "Game View";
	if (openSettings)
	{
		openSettings = false;
		ImGui::OpenPopup(title);
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetWorkCenter(), ImGuiCond_Appearing, {.5f, .5f});
	if (!ImGui::BeginPopup(title))
		return;
	ImGui::SeparatorText(title);
	DrawSettings();
	ImGui::EndPopup();
}

ImVec2 WindowGame::PrepareView(ImVec2 room, bool render)
{
	float2 choice = preset == customResolution ? float2(float(custom[0]), float(custom[1])) : choices[preset];
	if (preset == 0)
	{
		// Fill the room exactly. Rounding through a ratio can lose a pixel at some heights.
		windowSize = {std::max(1.f, floorf(room.x)), std::max(1.f, floorf(room.y))};
	}
	else
	{
		const float ratio = choice.x / choice.y;
		const float width = std::max(1.f, floorf(std::min(room.x, room.y * ratio)));
		windowSize = {width, std::max(1.f, roundf(width / std::max(.0001f, ratio)))};
	}
	resolution = preset >= firstResolution ? ImVec2(choice.x, choice.y) : windowSize;
	if (!render)
		return resolution;

	bound = camInstance->Bind(app.scene->generation, {resolution.x, resolution.y});
	if (!bound && windowSize.y >= 1 && app.ui->HasOverlay(SceneProperties::Instance()->root))
	{
		camInstance->gameView.ResizeTarget({resolution.x, resolution.y});
		bound = true;
	}
	return resolution;
}

void WindowGame::Update()
{
	visibleViewport = {};
	if (BeginEditorBackdrop(name.c_str(), area))
	{
		const ImVec2 room = ImGui::GetContentRegionAvail();
		PrepareView(room, true);
		if (!bound && !camInstance->Visible())
		{
			DrawCameraSetup();
		}
		else
		{
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, (room.x - windowSize.x) * .5f));
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.f, (room.y - windowSize.y) * .5f));
			RenderSpace();
		}
	}
	ImGui::End();
}

void WindowGame::RenderSpace()
{
	if (bound && camInstance->gameView.renderer && windowSize.y >= 1)
	{
		// A fixed resolution can be rescaled again to fit the Game panel.
		Camera& view = camInstance->gameView;
		ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
		const bool pixelated = camInstance->boundToken && view.Mapping(int(resolution.x), int(resolution.y)).pixelated;
		const bool nearest = pixelated && platform.DrawCallback_SetSamplerNearest && platform.DrawCallback_SetSamplerLinear;
		ImDrawList* list = ImGui::GetWindowDrawList();
		if (nearest)
			list->AddCallback(platform.DrawCallback_SetSamplerNearest, nullptr);
		ImTextureID texID = (ImTextureID)(intptr_t)view.renderer->GetUiTexture();
		ImGui::Image(texID, windowSize, ImVec2(0, 1), ImVec2(1, 0));
		if (nearest)
			list->AddCallback(platform.DrawCallback_SetSamplerLinear, nullptr);
		if (ImGui::IsItemVisible())
		{
			ImVec2 origin = ImGui::GetItemRectMin();
			origin.x += ImGui::GetStyle().ImageBorderSize;
			origin.y += ImGui::GetStyle().ImageBorderSize;
			visibleViewport = ImRect(origin, {origin.x + windowSize.x, origin.y + windowSize.y});
			visibleViewport.ClipWith(ImGui::GetCurrentWindow()->ClipRect);
			Scripts::gameFocused = ImGui::IsWindowFocused() && (!app.editor || !app.editor->SceneInputBlocked());
			PlayerAPI::SetGameViewport(origin.x, origin.y, windowSize.x, windowSize.y);
			if (camInstance->boundToken)
				Scripts::DrawGameGizmos(camInstance->gameView, origin.x, origin.y, windowSize.x, windowSize.y, ImGui::IsItemHovered());
		}
	}
}

void WindowGame::DrawCameraSetup()
{
	GameObject* root = SceneProperties::Instance()->root;
	const ImVec2 room = ImGui::GetContentRegionAvail();
	if (!root || room.x < 1.f || room.y < 1.f)
		return;

	const uint64_t rows = std::min<size_t>(camInstance->gameCameras.size(), 6);
	const float width = std::min(room.x, ImGui::GetFontSize() * 28);
	const float height = std::min(room.y, ImGui::GetFrameHeightWithSpacing() * (3.f + float(rows)));
	ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (room.x - width) * .5f);
	ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (room.y - height) * .5f);
	if (ImGui::BeginChild("##CameraSetup", {width, height}))
	{
		ImGui::TextWrapped("No camera is rendering to Game.");
		if (!GameTime::IsStopped() || app.scene->Playing())
		{
			ImGui::TextWrapped("Stop Play to choose or create a Main Camera.");
		}
		else if (app.scene->Locked())
		{
			ImGui::TextWrapped("Return to the scene to change its Main Camera.");
		}
		else
			CameraActions(*root);
	}
	ImGui::EndChild();
}

void WindowGame::CameraActions(GameObject& root)
{
	EditorHierarchy& tree = EditorProperties::Instance()->hierarchy;
	const std::vector<ComponentCamera*>& cameras = camInstance->gameCameras;
	const bool locked = tree.Locked(&root) ||
		std::ranges::any_of(cameras, [&](ComponentCamera* camera)
	{
		return camera->isMainCamera && tree.Protected(camera->owner);
	});
	if (locked)
		ImGui::TextWrapped("Unlock the scene or Main Camera in Hierarchy to make changes.");
	else if (!root.active)
		ImGui::TextWrapped("Activate the scene root in Hierarchy to use a camera.");

	const float buttonWidth = ImGui::CalcTextSize("Show in Hierarchy").x + 2 * ImGui::GetStyle().FramePadding.x;
	for (ComponentCamera* camera : cameras)
	{
		GameObject* object = camera->owner;
		if (!object)
			continue;
		const char* reason = nullptr;
		if (camera->camera.options.mode == CameraOptions::Mode::Texture)
			reason = "Render Texture";
		else if (!camera->active)
			reason = "Camera disabled";
		else if (!object->active)
			reason = "Inactive";
		else if (!camera->Eligible())
			reason = "Inactive parent";
		else if (tree.Protected(object))
			reason = "Locked";

		ImGui::PushID(object->uuid.c_str());
		if (reason || locked)
		{
			if (ImGui::Button("Show in Hierarchy", {buttonWidth, 0}) && revealCamera)
				revealCamera(object);
		}
		else if (ImGui::Button("Make Main", {buttonWidth, 0}))
		{
			camera->MakeMain();
			SceneProperties::Instance()->Select(object, false);
		}
		if (ImGui::GetContentRegionAvail().x > buttonWidth + ImGui::GetFontSize() * 6)
			ImGui::SameLine();
		if (reason)
			ImGui::TextWrapped("%s (%s)", object->name.c_str(), reason);
		else
			ImGui::TextWrapped("%s", object->name.c_str());
		ImGui::PopID();
	}
	if (!locked && root.active && ImGui::Button("Create Main Camera", {-1, 0}))
	{
		std::unique_ptr<GameObject> node = std::make_unique<GameObject>(EditorHierarchy::UniqueName(&root, "Main Camera"));
		ComponentCamera* camera = static_cast<ComponentCamera*>(node->CreateComponent(CAMERA));
		node->CreateComponent(AUDIO_LISTENER);
		root.AddChildren(node.get());
		node.release();
		camera->MakeMain();
		SceneProperties::Instance()->Select(camera->owner, false);
	}
}

void WindowGame::OpenSettings()
{
	openSettings = true;
}

ImVec2 WindowGame::Resolution() const
{
	return resolution;
}

ImVec2 WindowGame::DisplaySize() const
{
	return windowSize;
}

ImRect WindowGame::VisibleViewport() const
{
	return visibleViewport;
}
