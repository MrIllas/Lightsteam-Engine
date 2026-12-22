#pragma once
#include "EmberChat.h"
#include "EmberComposer.h"
#include "EmberTranscript.h"
#include "Window.h"
#include <functional>

class WindowAIChat : public Window
{
public:
	static constexpr const char* Title = "Ember";
	WindowAIChat(ModuleAI& module, std::function<void()> openConfiguration);
	void Start() override;
	void DrawOptions() override;

	void Update() override
	{
		if (!ImGui::FindWindowByName(Title) && !ImGui::FindWindowSettingsByID(ImHashStr(Title)))
		{
			// Keep the previous tab's position when opening Ember for the first time.
			if (auto* previous = ImGui::FindWindowSettingsByID(ImHashStr("AI Chat")))
			{
				auto layout = *previous;
				layout.ID = ImHashStr(Title);
				ImGui::ClearWindowSettings("AI Chat");
				*ImGui::CreateNewWindowSettings(Title) = layout;
			}
			else
				SetInitialLayout();
		}
		if (BeginWindow(ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse, {0, 0})) {
			if (chatFont) ImGui::PushFont(chatFont, 16.f);
			DrawChat();
			if (chatFont) ImGui::PopFont();
		}
		ImGui::End();
	}

private:
	ModuleAI& ai;
	Ember::Chats chats;
	std::function<void()> configure;
	EmberTranscript transcript;
	ImFont* chatFont = nullptr;
	EmberComposer composer;
	std::string search, rename;
	int shown = 0, editing = 0;
	bool sidebar = true, focus = false, scroll = false;
	enum class Dialog { None, Rename, Delete };
	Dialog pending = Dialog::None;

	void DrawChat();
	void DrawHeader(bool compact);
	void DrawSidebar(bool popup);
	void DrawConversation();
	void DrawDialogs();
	void ChatMenu(int id);
	void NewChat();

	static void SetInitialLayout()
	{
		for (const char* title : { "Inspector", "Code Editor" })
		{
			if (auto* window = ImGui::FindWindowByName(title); window && window->DockId)
			{
				ImGui::SetNextWindowDockID(window->DockId);
				return;
			}
		}
		ImGui::SetNextWindowSize({ 400, 500 });
	}
};
