#include "../Graphics.h"
#include "../EditorLogo.h"
#include "../Application.h"
#include "../GameConfig.h"
#include "ModuleNativeWindow.h"
#include "NativeWindowProperties.h"

ModuleNativeWindow::ModuleNativeWindow(Application* app, bool start_enabled) : Module(app, start_enabled)
{
	name = "NativeWindow";
}

// Destructor
ModuleNativeWindow::~ModuleNativeWindow()
{
}

// Called before render is available
bool ModuleNativeWindow::Init()
{
	bool ret = true;

	nativeWindowProps = NativeWindowProperties::Instance();

	if (!SDL_Init(SDL_INIT_VIDEO))
	{
		LOG(LOG_TYPE::ERRO, "SDL_VIDEO could not initialize! SDL_Error: %s\n", SDL_GetError());
		ret = false;
	}
	else
	{
		LOG(LOG_TYPE::ENGINE, "INIT: SDL Vulkan window.");
		if (auto game = App->game) {
            nativeWindowProps->title = game->product;
            nativeWindowProps->w = game->width;
            nativeWindowProps->h = game->height;
            nativeWindowProps->wMin = 320;
            nativeWindowProps->hMin = 180;
            if (game->mode == "Fullscreen") nativeWindowProps->flags |= SDL_WINDOW_FULLSCREEN;
            else if (game->mode == "Borderless") nativeWindowProps->flags |= SDL_WINDOW_BORDERLESS;
            else nativeWindowProps->flags |= SDL_WINDOW_RESIZABLE;
        }
        // Create the native window.
		nativeWindowProps->window = SDL_CreateWindow(nativeWindowProps->title.c_str(), nativeWindowProps->w, nativeWindowProps->h, nativeWindowProps->flags);

		if(nativeWindowProps->window == NULL)
		{
			LOG(LOG_TYPE::ERRO, "Native window could not be created! SDL_Error: %s\n", SDL_GetError());
			return false;
		}
		if (!App->game)
			EditorLogo::setWindowIcon(nativeWindowProps->window);
		SDL_SetWindowPosition(nativeWindowProps->window, nativeWindowProps->x, nativeWindowProps->y);

		SDL_SetWindowMinimumSize(nativeWindowProps->window, nativeWindowProps->wMin, nativeWindowProps->hMin);
	}

	return ret;
}

UpdateStatus ModuleNativeWindow::PreUpdate()
{
	return UPDATE_CONTINUE;
}

// Called before quitting
bool ModuleNativeWindow::CleanUp()
{
	LOG(LOG_TYPE::ENGINE, "Destroying SDL window and quitting all SDL systems");

	// Release the native window and its properties.
	Graphics::shutdown();
	NativeWindowProperties::Delete();

	//Quit SDL subsystems
	SDL_Quit();
	return true;
}

void ModuleNativeWindow::SetTitle(const char* title)
{
	SDL_SetWindowTitle(nativeWindowProps->window, title);
}

#pragma region Save/Load Settings

void ModuleNativeWindow::LoadSettingsData(pugi::xml_node& load)
{
	nativeWindowProps->brightness = SDL_clamp(load.child("Brightness").attribute("value").as_float(1.0f), 0.1f, 1.0f);
	nativeWindowProps->fullScreenDesktop = load.child("FullscreenDesktop").attribute("value").as_bool();
	nativeWindowProps->fullscreen = load.child("Fullscreen").attribute("value").as_bool();
	nativeWindowProps->resizable = load.child("Resizable").attribute("value").as_bool();
	nativeWindowProps->borderless = load.child("Borderless").attribute("value").as_bool();
	nativeWindowProps->maximized = load.child("Maximized").attribute("value").as_bool();

	if (nativeWindowProps->maximized) SDL_MaximizeWindow(nativeWindowProps->window);
	else
	{
		nativeWindowProps->w = load.child("Resolution").attribute("Width").as_int();
		nativeWindowProps->h = load.child("Resolution").attribute("Height").as_int();
		SDL_SetWindowSize(nativeWindowProps->window, nativeWindowProps->w, nativeWindowProps->h);
		SDL_SetWindowPosition(nativeWindowProps->window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
	}
	nativeWindowProps->ToggleBorderless();
	nativeWindowProps->ToggleResizable();
	if (nativeWindowProps->fullScreenDesktop) nativeWindowProps->ToggleFullscreenDesktop();
	else if (nativeWindowProps->fullscreen) nativeWindowProps->ToggleFullscreen();
}

void ModuleNativeWindow::SaveSettingsData(pugi::xml_node& save)
{
	save.child("Brightness").attribute("value") = nativeWindowProps->brightness;
	save.child("FullscreenDesktop").attribute("value") = nativeWindowProps->fullScreenDesktop;
	save.child("Fullscreen").attribute("value") = nativeWindowProps->fullscreen;
	save.child("Resizable").attribute("value") = nativeWindowProps->resizable;
	save.child("Borderless").attribute("value") = nativeWindowProps->borderless;
	save.child("Maximized").attribute("value") = SDL_GetWindowFlags(nativeWindowProps->window) & SDL_WINDOW_MAXIMIZED ? true : false;

	SDL_GetWindowSize(nativeWindowProps->window, &nativeWindowProps->w, &nativeWindowProps->h);
	save.child("Resolution").attribute("Width") = nativeWindowProps->w;
	save.child("Resolution").attribute("Height") = nativeWindowProps->h;
}

#pragma endregion Save & Load of Settings
