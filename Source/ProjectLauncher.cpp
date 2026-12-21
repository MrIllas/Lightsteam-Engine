#include "ProjectLauncher.h"

#include "Graphics.h"
#include "ProjectWindow.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_vulkan.h"
#include <SDL3/SDL.h>
#include <stdexcept>

namespace
{
    struct Launcher
    {
        SDL_Window* window = nullptr;

        void initialize()
        {
            if (!SDL_Init(SDL_INIT_VIDEO))
                throw std::runtime_error(SDL_GetError());

            const auto flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
            window = SDL_CreateWindow("Lightsteam Engine - Project Manager", 1152, 800, flags);
            if (!window)
                throw std::runtime_error(SDL_GetError());

            SDL_SetWindowMinimumSize(window, 760, 440);
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

            Graphics::initialize(window, SDL_getenv("LIGHTSTEAM_VK_VALIDATION") != nullptr);
            Graphics::initUI();
        }

        bool pollEvents()
        {
            SDL_Event event;
            while (SDL_PollEvent(&event))
            {
                ImGui_ImplSDL3_ProcessEvent(&event);
                switch (event.type)
                {
                case SDL_EVENT_QUIT:
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                    return false;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                case SDL_EVENT_WINDOW_RESTORED:
                    Graphics::resize();
                    break;
                }
            }
            return true;
        }

        ~Launcher()
        {
            Graphics::shutdown();
            if (ImGui::GetCurrentContext())
                ImGui::DestroyContext();
            if (window)
                SDL_DestroyWindow(window);
            SDL_Quit();
        }
    };
}

std::string Projects::launchEditor()
{
    Launcher launcher;
    launcher.initialize();
    ProjectWindow projects(launcher.window);

    while (launcher.pollEvents())
    {
        if (SDL_GetWindowFlags(launcher.window) & SDL_WINDOW_MINIMIZED)
        {
            SDL_Delay(100);
            continue;
        }

        Graphics::beginFrame();
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        projects.draw();
        ImGui::Render();
        Graphics::present(ImGui::GetDrawData());

        if (!projects.openedName().empty())
            return projects.openedName();
    }

    return {};
}
