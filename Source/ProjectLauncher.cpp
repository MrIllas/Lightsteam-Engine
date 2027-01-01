#include "ProjectLauncher.h"

#include "Graphics.h"
#include "ShaderManager.h"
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
		pugi::xml_document config;

		void LoadPlacement()
		{
			char* directory = SDL_GetPrefPath("Lightsteam", "Engine");
			if (!directory)
			{
				SDL_Log("Cannot locate Project Manager settings: %s", SDL_GetError());
				return;
			}
			settings = Projects::FromUtf8(directory) / "ProjectManager.xml";
			SDL_free(directory);
			const pugi::xml_parse_result result = config.load_file(settings.c_str());
			if (result.status == pugi::status_file_not_found)
				return;
			if (!result || !config.child("Window"))
			{
				SDL_Log("Cannot read ProjectManager.xml: %s", result ? "missing Window" : result.description());
				config.reset();
				settings.clear();
				return;
			}
			placement.Load(config.child("Window"), 760, 440);
		}

		void SaveSettings(const ProjectWindow& projects)
		{
			if (settings.empty())
				return;
			placement.Capture(window);
			pugi::xml_document xml;
			placement.Save(xml.append_child("Window"));
			projects.SaveSorting(xml.append_child("Sorting"));
			try
			{
				std::ostringstream data;
				xml.save(data);
				GameFiles::Replace(settings, data.str());
			}
			catch (const std::exception& error)
			{
				SDL_Log("Cannot save ProjectManager.xml: %s", error.what());
			}
		}

		void Initialize()
		{
			if (!SDL_Init(SDL_INIT_VIDEO))
			{
				throw std::runtime_error(SDL_GetError());
			}

			const uint64_t flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
			LoadPlacement();
			window = SDL_CreateWindow("Lightsteam Engine - Project Manager", placement.width, placement.height, flags);
			if (!window)
			{
				throw std::runtime_error(SDL_GetError());
			}

			SDL_SetWindowMinimumSize(window, 760, 440);
			if (placement.maximized && !SDL_MaximizeWindow(window))
			{
				SDL_Log("Cannot maximize Project Manager: %s", SDL_GetError());
			}
			IMGUI_CHECKVERSION();
			ImGui::CreateContext();
			ImGuiIO& io = ImGui::GetIO();
			io.IniFilename = nullptr;
			io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

			Graphics::Initialize(window, SDL_getenv("LIGHTSTEAM_VK_VALIDATION") != nullptr);
			Graphics::InitUI();
		}

		bool PollEvents(ProjectWindow& projects)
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
					case SDL_EVENT_DROP_FILE:
						projects.DropFile(event.drop.data);
						break;
					case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
					case SDL_EVENT_WINDOW_RESTORED:
						Graphics::Resize();
						break;
				}
			}
			placement.Capture(window);
			return true;
		}

		~Launcher()
		{
			// Vault previews lazily load built-ins on the launcher's Vulkan device.
			// The editor creates its own device after this launcher has closed.
			ShaderManager::Shutdown();
			Graphics::Shutdown();
			if (ImGui::GetCurrentContext())
			{
				ImGui::DestroyContext();
			}
			if (window)
			{
				SDL_DestroyWindow(window);
			}
			SDL_Quit();
		}
	};
}

std::string Projects::LaunchEditor()
{
	Launcher launcher;
	launcher.Initialize();
	ProjectWindow projects(launcher.window, launcher.config.child("Sorting"));

	while (launcher.PollEvents(projects))
	{
		if (SDL_GetWindowFlags(launcher.window) & SDL_WINDOW_MINIMIZED)
		{
			SDL_Delay(100);
			continue;
		}

		Graphics::Frame frame = Graphics::BeginFrame();
		ImGui_ImplVulkan_NewFrame();
		ImGui_ImplSDL3_NewFrame();
		ImGui::NewFrame();
		projects.Draw();
		ImGui::Render();
		Graphics::Present(frame, ImGui::GetDrawData());

		if (!projects.OpenedName().empty())
		{
			break;
		}
	}

	launcher.SaveSettings(projects);
	return projects.OpenedName();
}
