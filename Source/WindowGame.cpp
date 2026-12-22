#include "WindowGame.h"
#include "ScriptRuntime.h"
#include "PlayerAPI.h"
#include <stdint.h>

#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "Renderer.h"
#include "FrameBuffer.h"

WindowGame::WindowGame(bool enabled) : Window(enabled)
{
	name = "Game";

	windowSize = { 0, 0 };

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
	LookForCamera();

	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar;
	flags |= ImGuiWindowFlags_NoScrollWithMouse;
	
	if (BeginWindow(flags))
	{
		if (mainCamera != nullptr)
		{
			ImVec2 aux = ImGui::GetContentRegionAvail();
			aux.x = std::floor(aux.x);
			aux.y = std::round(aux.x * 9 / 16);


			if (aux.x >= 1 && aux.y >= 1 && (!mainCamera->camera.renderer || aux.x != windowSize.x || aux.y != windowSize.y))
			{
				windowSize.x = aux.x;
				windowSize.y = aux.y;
				Resize();
			}
		}
		RenderSpace();
	}
	ImGui::End();
}

void WindowGame::Resize()
{
	mainCamera->camera.ResizeTarget({ windowSize.x, windowSize.y });
}

void WindowGame::LookForCamera()
{
	const auto index = camInstance->mainCameraId;
	auto* current = index >= 0 && size_t(index) < camInstance->gameCameras.size() ? camInstance->gameCameras[index] : nullptr;
	if (current != mainCamera)
	{
		mainCamera = current;
		windowSize = { 0, 0 };
	}
}
		

void WindowGame::RenderSpace()
{
	if (mainCamera && mainCamera->camera.renderer && windowSize.y >= 1)
	{

		float aux = (ImGui::GetWindowHeight() + 20 - windowSize.y) * 0.5f;
		ImGui::SetCursorPosY(aux);
		ImTextureID texID = (ImTextureID)(intptr_t)mainCamera->camera.renderer->GetFrameBufffer()->GetTextureBuffer();
		ImGui::Image(texID, windowSize, ImVec2(0, 1), ImVec2(1, 0));
        if (ImGui::IsItemVisible()) {
            auto origin = ImGui::GetItemRectMin();
            origin.x += ImGui::GetStyle().ImageBorderSize;
            origin.y += ImGui::GetStyle().ImageBorderSize;
            visibleViewport = ImRect(origin, {origin.x + windowSize.x, origin.y + windowSize.y});
            visibleViewport.ClipWith(ImGui::GetCurrentWindow()->ClipRect);
            Scripts::gameFocused = ImGui::IsWindowFocused();
            PlayerAPI::setGameViewport(origin.x, origin.y, windowSize.x, windowSize.y);
            Scripts::drawGameGizmos(mainCamera->camera, origin.x, origin.y, windowSize.x, windowSize.y, ImGui::IsItemHovered());
        }
	}	
	else
	{
		std::string text = "No Main Camera set!";
		float font_size = ImGui::GetFontSize() * text.size() / 2;
		ImGui::SameLine(ImGui::GetWindowSize().x / 2 - font_size + (font_size / 2));

		ImGui::SetWindowFontScale(3);
		ImGui::SetCursorPosY(ImGui::GetWindowSize().y / 2);
		ImGui::Text(text.c_str());
	}
		
}
