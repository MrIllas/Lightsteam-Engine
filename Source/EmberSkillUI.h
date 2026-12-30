#pragma once
#include "EmberChat.h"
#include "EmberTranscript.h"
#include <ImGui/imgui.h>
#include <ImGui/imgui_internal.h>
#include <future>

namespace Ember
{
	class MentionInput
	{
	public:
		bool Draw(const char* label, std::string& value, ImVec2 size, Skills& skills,
			Conversation* chat = nullptr, ChatSession* chatSession = nullptr);
		bool Active() const { return owner && ImGui::GetActiveID() == owner; }
		bool Suggesting() const { return Active() && !candidates.empty(); }

	private:
		struct Item
		{
			std::string group, label, id, description;
		};
		std::vector<Item> candidates;
		std::string query, closed;
		int selected = 0;
		ImGuiID owner = 0;
		size_t start = 0, end = 0;
		void Search(Skills& skills, ChatSession* chatSession);
	};

	struct SkillSettings
	{
		std::string search, notice, removing;
		std::optional<Skill> pending;
		std::future<std::string> chosen;
		void Draw(Skills& skills);
		void DrawSubagents(ModuleAI& ai);
	};

	struct ProjectInstructions
	{
		Skills* skills = nullptr;
		std::string original, text, notice;
		int mode = 1;
		MentionInput input;
		EmberTranscript preview;
		void Draw();
	};
}
