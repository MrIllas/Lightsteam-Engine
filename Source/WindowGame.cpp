#include "WindowGame.h"
#include "ModuleScene.h"
#include "Application.h"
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
	bound=false;

	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar;
	flags |= ImGuiWindowFlags_NoScrollWithMouse;
	
	if (BeginWindow(flags))
	{
        const float width=std::floor(ImGui::GetContentRegionAvail().x);
        windowSize={width,std::round(width*9/16)};
        bound=camInstance->Bind(app.scene->generation,{windowSize.x,windowSize.y});
		RenderSpace();
	}
	ImGui::End();
}

void WindowGame::RenderSpace()
{
	if (bound && camInstance->gameView.renderer && windowSize.y >= 1)
	{

		float aux = (ImGui::GetWindowHeight() + 20 - windowSize.y) * 0.5f;
		ImGui::SetCursorPosY(aux);
		ImTextureID texID = (ImTextureID)(intptr_t)camInstance->gameView.renderer->GetFrameBufffer()->GetTextureBuffer();
		ImGui::Image(texID, windowSize, ImVec2(0, 1), ImVec2(1, 0));
        if (ImGui::IsItemVisible()) {
            auto origin = ImGui::GetItemRectMin();
            origin.x += ImGui::GetStyle().ImageBorderSize;
            origin.y += ImGui::GetStyle().ImageBorderSize;
            visibleViewport = ImRect(origin, {origin.x + windowSize.x, origin.y + windowSize.y});
            visibleViewport.ClipWith(ImGui::GetCurrentWindow()->ClipRect);
            Scripts::gameFocused = ImGui::IsWindowFocused();
            PlayerAPI::setGameViewport(origin.x, origin.y, windowSize.x, windowSize.y);
            Scripts::drawGameGizmos(camInstance->gameView, origin.x, origin.y, windowSize.x, windowSize.y, ImGui::IsItemHovered());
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
