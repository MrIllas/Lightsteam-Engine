#include "../Globals.h"
#include "NativeWindowProperties.h"

NativeWindowProperties::NativeWindowProperties()
{
	title = "Lightsteam Engine v.";
	title += std::to_string(ENGINE_VERSION_MAJOR);
	title += ".";
	title += std::to_string(ENGINE_VERSION_MINOR);
	title += ".";
	title += std::to_string(ENGINE_VERSION_PATCH);

	x = SDL_WINDOWPOS_CENTERED;
	y = SDL_WINDOWPOS_CENTERED;
	w = 1600;
	h = 900;
	wMin = 640;
	hMin = 360;
	wMax = 1920;
	hMax = 1080;
	flags = SDL_WINDOW_VULKAN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
	brightness = 1.0f;
}

NativeWindowProperties* NativeWindowProperties::Instance()
{
	if (nativeWindowProps == nullptr) nativeWindowProps = new NativeWindowProperties();

	return nativeWindowProps;
}

void NativeWindowProperties::Delete()
{
	if (nativeWindowProps != nullptr)
	{

		// Destroy the native window.
		if (nativeWindowProps->window != NULL)
		{
			SDL_DestroyWindow(nativeWindowProps->window);
		}

		RELEASE(nativeWindowProps);
	}
}

void NativeWindowProperties::ToggleFullscreenDesktop()
{
	if (fullScreenDesktop)
	{
		if (!SDL_SetWindowFullscreenMode(window, nullptr))
		{
			fullScreenDesktop = false;
			return;
		}
		fullscreen = false;
	}
	if (!SDL_SetWindowFullscreen(window, fullScreenDesktop)) fullScreenDesktop = !fullScreenDesktop;
}

void NativeWindowProperties::ToggleFullscreen()
{
	if (fullscreen)
	{
		SDL_DisplayMode mode{};
		if (!SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(window), w, h, 0, true, &mode) ||
			!SDL_SetWindowFullscreenMode(window, &mode))
		{
			fullscreen = false;
			return;
		}
		fullScreenDesktop = false;
	}
	if (!SDL_SetWindowFullscreen(window, fullscreen)) fullscreen = !fullscreen;
}

void NativeWindowProperties::ToggleResizable()
{
	SDL_SetWindowResizable(window, resizable);
}

void NativeWindowProperties::ToggleBorderless()
{
	SDL_SetWindowBordered(window, !borderless);
}

NativeWindowProperties* NativeWindowProperties::nativeWindowProps = nullptr;
