#pragma once
#include <string_view>

namespace Ember
{
    using Permissions = unsigned;
    namespace Access
    {
        constexpr Permissions Scene = 1, Game = 2, Hierarchy = 4, Inspector = 8, Library = 16,
            Code = 32, Console = 64, Chat = 128, Configuration = 256, Project = 512, About = 1024;
        constexpr Permissions defaults = Scene | Game | Hierarchy | Inspector | Library | Code | Console;
    }

    struct Panel { const char* title; Permissions bit; const char* purpose; };
    inline constexpr Panel panels[] = {
        {"Scene", Access::Scene, "Scene files and placement"},
        {"Game", Access::Game, "Game playback"},
        {"Hierarchy", Access::Hierarchy, "Scene objects"},
        {"Inspector", Access::Inspector, "Components and properties"},
        {"Library", Access::Library, "Project assets"},
        {"Code Editor", Access::Code, "Scripts and shaders"},
        {"Console", Access::Console, "Editor logs"},
        {"Ember", Access::Chat, "Conversation management"},
        {"Configuration", Access::Configuration, "Editor settings"},
        {"Project Settings", Access::Project, "Project settings and builds"},
        {"About", Access::About, "Engine information under Help"}
    };
    struct WindowGroup { const char* title; Permissions members; };
    inline constexpr WindowGroup windowGroups[] = {
        {"Scene & Game", Access::Scene | Access::Game | Access::Hierarchy | Access::Inspector},
        {"Development", Access::Library | Access::Code | Access::Console | Access::Chat},
        {"Settings", Access::Configuration | Access::Project},
        {"Help", Access::About}
    };

    inline Permissions windowBit(std::string_view title)
    {
        for (auto panel : panels) if (title == panel.title) return panel.bit;
        return 0;
    }
}
