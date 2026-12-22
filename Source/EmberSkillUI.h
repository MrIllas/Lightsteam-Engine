#pragma once
#include "EmberChat.h"
#include "EmberTranscript.h"
#include <ImGui/imgui.h>
#include <future>

namespace Ember
{
    class MentionInput
    {
    public:
        bool draw(const char* label,std::string& value,ImVec2 size,Skills& skills,
                  Conversation* chat=nullptr,Chats* chats=nullptr);
    private:
        struct Item { std::string group,label,id,description; };
        std::vector<Item> candidates;
        std::string query, closed;
        int selected=0;
        ImGuiID owner=0;
        size_t start=0,end=0;
        void search(Skills& skills,Chats* chats);
    };

    struct SkillSettings
    {
        std::string search,notice,removing;
        std::optional<Skill> pending;
        std::future<std::string> chosen;
        void draw(Skills& skills);
    };

    struct ProjectInstructions
    {
        Skills* skills=nullptr;
        std::string original,text,notice;
        int mode=1;
        MentionInput input;
        EmberTranscript preview;
        void draw();
    };
}
