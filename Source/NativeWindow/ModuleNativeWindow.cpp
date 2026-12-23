#include "../GraphicsTest.h"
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
		if (!App->game) nativeWindowProps->flags |= SDL_WINDOW_RESIZABLE;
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
        if (Graphics::Test::take(Graphics::Test::Fault::Window))
            SDL_SetError("Injected SDL_CreateWindow failure");
        else
            nativeWindowProps->window = SDL_CreateWindow(nativeWindowProps->title.c_str(), nativeWindowProps->w,
                nativeWindowProps->h, nativeWindowProps->flags);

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
	if (!App->game) placement.capture(nativeWindowProps->window);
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
	nativeWindowProps->resizable = load.child("Resizable").attribute("value").as_bool(true);
	nativeWindowProps->borderless = load.child("Borderless").attribute("value").as_bool();

	auto& props = *nativeWindowProps;
	placement.load(load, props.wMin, props.hMin);
	props.w = placement.width;
	props.h = placement.height;
	props.ToggleBorderless();
	props.ToggleResizable();
	SDL_SetWindowSize(props.window, props.w, props.h);
	SDL_SetWindowPosition(props.window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
	if (placement.maximized && props.resizable && !SDL_MaximizeWindow(props.window))
		LOG(LOG_TYPE::ERRO, "Cannot maximize editor window: %s", SDL_GetError());
	if (props.fullScreenDesktop) props.ToggleFullscreenDesktop();
	else if (props.fullscreen) props.ToggleFullscreen();
}

void ModuleNativeWindow::SaveSettingsData(pugi::xml_node& save)
{
	auto& props = *nativeWindowProps;
	placement.capture(props.window);
	placement.save(save);
	const auto flags = SDL_GetWindowFlags(props.window);
	const bool fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
	const bool exclusive = fullscreen && SDL_GetWindowFullscreenMode(props.window);
	WindowPlacement::field(save, "Brightness") = props.brightness;
	WindowPlacement::field(save, "FullscreenDesktop") = fullscreen && !exclusive;
	WindowPlacement::field(save, "Fullscreen") = exclusive;
	WindowPlacement::field(save, "Resizable") = props.resizable;
	WindowPlacement::field(save, "Borderless") = props.borderless;
}

#pragma endregion Save & Load of Settings
