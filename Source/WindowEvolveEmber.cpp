#include "WindowEvolveEmber.h"
#include "WindowAIChat.h"
#include <ImGui/imgui_internal.h>

WindowEvolveEmber::WindowEvolveEmber(ModuleAI& ai) : ai(ai)
{
	name = Title;
}

void WindowEvolveEmber::Update()
{
	if (!ImGui::FindWindowByName(Title) && !ImGui::FindWindowSettingsByID(ImHashStr(Title)))
	{
		SetInitialLayout();
	}
	if (BeginWindow())
	{
		panel.Draw(ai);
	}
	ImGui::End();
}

void WindowEvolveEmber::SetInitialLayout()
{
	ImGui::SetNextWindowSize({520, 640});
	for (const char* title : {WindowAIChat::Title, Ember::previousChatTitle, "Inspector"})
	{
		// A closed window may only have its saved position.
		ImGuiID dock = 0;
		if (const auto* window = ImGui::FindWindowByName(title)) dock = window->DockId;
		else if (const auto* saved = ImGui::FindWindowSettingsByID(ImHashStr(title))) dock = saved->DockId;
		if (!dock) continue;
		ImGui::SetNextWindowDockID(dock);
		return;
	}
}
