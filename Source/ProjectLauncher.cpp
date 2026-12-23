#include "ProjectLauncher.h"

#include "Graphics.h"
#include "GameConfig.h"
#include "NativeWindow/WindowPlacement.h"
#include "ProjectCatalog.h"
#include <sstream>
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
        WindowPlacement placement{1152, 800};
        std::filesystem::path settings;

        void loadPlacement()
        {
            char* directory = SDL_GetPrefPath("Lightsteam", "Engine");
            if (!directory) {
                SDL_Log("Cannot locate Project Manager settings: %s", SDL_GetError());
                return;
            }
            settings = Projects::fromUtf8(directory) / "ProjectManager.xml";
            SDL_free(directory);
            pugi::xml_document xml;
            const auto result = xml.load_file(settings.c_str());
            if (result.status == pugi::status_file_not_found) return;
            if (!result || !xml.child("Window")) {
                SDL_Log("Cannot read ProjectManager.xml: %s", result ? "missing Window" : result.description());
                settings.clear();
                return;
            }
            placement.load(xml.child("Window"), 760, 440);
        }

        void savePlacement()
        {
            if (settings.empty()) return;
            placement.capture(window);
            pugi::xml_document xml;
            placement.save(xml.append_child("Window"));
            try {
                std::ostringstream data;
                xml.save(data);
                GameFiles::replace(settings, data.str());
            } catch (const std::exception& error) {
                SDL_Log("Cannot save ProjectManager.xml: %s", error.what());
            }
        }

        void initialize()
        {
            if (!SDL_Init(SDL_INIT_VIDEO))
                throw std::runtime_error(SDL_GetError());

            const auto flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
            loadPlacement();
            window = SDL_CreateWindow("Lightsteam Engine - Project Manager", placement.width, placement.height, flags);
            if (!window)
                throw std::runtime_error(SDL_GetError());

            SDL_SetWindowMinimumSize(window, 760, 440);
            if (placement.maximized && !SDL_MaximizeWindow(window))
                SDL_Log("Cannot maximize Project Manager: %s", SDL_GetError());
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
            placement.capture(window);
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

        auto frame = Graphics::beginFrame();
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        projects.draw();
        ImGui::Render();
        Graphics::present(frame, ImGui::GetDrawData());

        if (!projects.openedName().empty())
            break;
    }

    launcher.savePlacement();
    return projects.openedName();
}
