#include "ModuleUI.h"
#include "WindowGame.h"
#include "ModuleScene.h"
#include "Application.h"
#include "GameTime.h"
#include "ScriptRuntime.h"
#include "PlayerAPI.h"
#include <stdint.h>

#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "Renderer.h"
#include "FrameBuffer.h"

WindowGame::WindowGame(Application& app, bool enabled) : Window(enabled), app(app)
{
	name = "Game";

	windowSize = {0, 0};
}

WindowGame::~WindowGame()
{
}

void WindowGame::Start()
{
	camInstance = CameraProperties::Instance();
}

void WindowGame::Update()
{
	visibleViewport = {};
	bound = false;

	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar;
	flags |= ImGuiWindowFlags_NoScrollWithMouse;
	// Keys belong to the game during Play, not to the toolbar.
	if (!GameTime::IsStopped()) flags |= ImGuiWindowFlags_NoNavInputs;

	if (BeginWindow(flags))
	{
		// Aspect ratios come first, then the resolutions and the custom one.
		static const char* modes[] = {"Free Aspect", "16:9", "16:10", "21:9", "32:9", "4:3", "9:16",
			"1280 x 720", "1920 x 1080", "2560 x 1440", "3840 x 2160", "Custom"};
		static const float2 choices[] = {{0, 0}, {16, 9}, {16, 10}, {21, 9}, {32, 9}, {4, 3}, {9, 16},
			{1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
		constexpr int firstResolution = 7, customResolution = IM_ARRAYSIZE(modes) - 1;
		ImGui::SetNextItemWidth(142);
		ImGui::Combo("##Aspect", &preset, modes, IM_ARRAYSIZE(modes));
		ImGui::SameLine();
		auto& stats = app.ui->renderer.previous;
		ImGui::TextDisabled("%zu UI / %zu batches", stats.elements, stats.batches);
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Layout %.2f ms  Draw %.2f ms  CPU layers %zu  GPU composites %zu  Cache %.1f MiB", stats.layoutMs, stats.drawMs,
							  stats.cpuLayers, stats.gpuComposites, stats.cacheBytes / 1048576.);
		if (preset == customResolution)
		{
			ImGui::SameLine();
			ImGui::SetNextItemWidth(162);
			ImGui::InputInt2("##Resolution", custom);
			for (auto& dim : custom)
				dim = std::clamp(dim, 1, 8192);
		}
		auto room = ImGui::GetContentRegionAvail();
		auto choice = preset == customResolution ? float2(float(custom[0]), float(custom[1])) : choices[preset];
		float ratio = preset == 0 ? room.x / std::max(1.f, room.y) : choice.x / choice.y;
		float width = std::max(1.f, floorf(std::min(room.x, room.y * ratio)));
		windowSize = {width, std::max(1.f, roundf(width / std::max(.0001f, ratio)))};
		resolution = preset >= firstResolution ? ImVec2(choice.x, choice.y) : windowSize;
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, (room.x - windowSize.x) * .5f));
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.f, (room.y - windowSize.y) * .5f));
		bound = camInstance->Bind(app.scene->generation, {resolution.x, resolution.y});
		if (!bound && windowSize.y >= 1 && app.ui->HasOverlay(SceneProperties::Instance()->root))
		{
			camInstance->gameView.ResizeTarget({resolution.x, resolution.y});
			bound = true;
		}
		RenderSpace();
	}
	ImGui::End();
}

void WindowGame::RenderSpace()
{
	if (bound && camInstance->gameView.renderer && windowSize.y >= 1)
	{
		// A fixed resolution can be rescaled again to fit the Game panel.
		auto& view = camInstance->gameView;
		auto& platform = ImGui::GetPlatformIO();
		const bool pixelated = camInstance->boundToken && view.Mapping(int(resolution.x), int(resolution.y)).pixelated;
		const bool nearest = pixelated && platform.DrawCallback_SetSamplerNearest && platform.DrawCallback_SetSamplerLinear;
		auto* list = ImGui::GetWindowDrawList();
		if (nearest) list->AddCallback(platform.DrawCallback_SetSamplerNearest, nullptr);
		ImTextureID texID = (ImTextureID)(intptr_t)view.renderer->GetFrameBufffer()->GetTextureBuffer();
		ImGui::Image(texID, windowSize, ImVec2(0, 1), ImVec2(1, 0));
		if (nearest) list->AddCallback(platform.DrawCallback_SetSamplerLinear, nullptr);
		if (ImGui::IsItemVisible())
		{
			auto origin = ImGui::GetItemRectMin();
			origin.x += ImGui::GetStyle().ImageBorderSize;
			origin.y += ImGui::GetStyle().ImageBorderSize;
			visibleViewport = ImRect(origin, {origin.x + windowSize.x, origin.y + windowSize.y});
			visibleViewport.ClipWith(ImGui::GetCurrentWindow()->ClipRect);
			Scripts::gameFocused = ImGui::IsWindowFocused();
			PlayerAPI::SetGameViewport(origin.x, origin.y, windowSize.x, windowSize.y);
			if (camInstance->boundToken)
				Scripts::DrawGameGizmos(camInstance->gameView, origin.x, origin.y, windowSize.x, windowSize.y, ImGui::IsItemHovered());
		}
	}
	else
	{
		std::string text = "No Main Camera set!";
		float fontSize = ImGui::GetFontSize() * text.size() / 2;
		ImGui::SameLine(ImGui::GetWindowSize().x / 2 - fontSize + (fontSize / 2));

		ImGui::SetWindowFontScale(3);
		ImGui::SetCursorPosY(ImGui::GetWindowSize().y / 2);
		ImGui::Text(text.c_str());
	}
}
