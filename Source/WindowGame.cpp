#include "WindowGame.h"
#include <stdint.h>

#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "Renderer.h"
#include "FrameBuffer.h"

WindowGame::WindowGame(bool enabled) : Window(enabled)
{
	name = "Game";

	windowSize = { 0, 0 };

	cameraID = -1;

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
	if (cameraID != camInstance->mainCameraId) LookForCamera();

	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar;
	flags |= ImGuiWindowFlags_NoScrollWithMouse;
	
	if (ImGui::Begin(name.c_str(), 0, flags))
	{
		if (mainCamera != nullptr)
		{
			ImVec2 pos = ImGui::GetWindowPos();
			ImVec2 size = ImGui::GetWindowSize();
			size.x += pos.x;
			size.y += pos.y;

			ImVec2 aux = ImGui::GetContentRegionAvail();
			aux.y = (aux.x / 16) * 9;


			if (aux.x != windowSize.x || aux.y != windowSize.y)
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
	if (mainCamera->camera.renderer == nullptr)
	{
		mainCamera->camera.SetRenderer({ windowSize.x, windowSize.y });
	}
	else
	{
		mainCamera->camera.renderer->Resize({ windowSize.x, windowSize.y });
	}
}

void WindowGame::LookForCamera()
{
	if (camInstance->gameCameras.size() != 0 && camInstance->mainCameraId != -1)
	{
		cameraID = camInstance->mainCameraId;
		mainCamera = camInstance->gameCameras.at(cameraID);
		Resize();
	}
	else
	{
		mainCamera = nullptr;
		cameraID = -1;
		camInstance->mainCameraId = 0;
	}
}
		

void WindowGame::RenderSpace()
{
	if (mainCamera != nullptr)
	{
		if (mainCamera->isMainCamera == false) mainCamera->isMainCamera = true;

		float aux = (ImGui::GetWindowHeight() + 20 - windowSize.y) * 0.5f;
		ImGui::SetCursorPosY(aux);
		ImTextureID texID = (ImTextureID)(intptr_t)mainCamera->camera.renderer->GetFrameBufffer()->GetTextureBuffer();
		ImGui::Image(texID, windowSize, ImVec2(0, 1), ImVec2(1, 0));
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
