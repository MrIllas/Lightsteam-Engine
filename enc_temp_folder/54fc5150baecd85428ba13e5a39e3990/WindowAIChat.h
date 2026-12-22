#pragma once
#include "Window.h"

class WindowAIChat : public Window
{
public:
	static constexpr const char* Title = "Ember";
	WindowAIChat() { name = Title; }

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
			{
				for (const char* title : { "Inspector", "Code Editor" })
				{
					if (auto* window = ImGui::FindWindowByName(title); window && window->DockId)
					{
						ImGui::SetNextWindowDockID(window->DockId, ImGuiCond_FirstUseEver);
						break;
					}
				}
				ImGui::SetNextWindowSize({ 400, 500 }, ImGuiCond_FirstUseEver);
			}
		}
		BeginWindow();
		ImGui::End();
	}
};
