#include "EditorLogo.h"

namespace EditorLogo
{
	Surface Load(const char* file)
	{
		const char* base = SDL_GetBasePath();
		const std::string path = std::string(base ? base : "") + "Resources/icons/Logo/" + file;
		Surface image(SDL_LoadPNG(path.c_str()), SDL_DestroySurface);
		if (!image)
		{
			SDL_Log("Could not load %s: %s", path.c_str(), SDL_GetError());
		}
		return image;
	}

	void SetWindowIcon(SDL_Window* window)
	{
		if (Surface icon = Load("logo.png"))
		{
			SDL_SetWindowIcon(window, icon.get());
		}
	}
}
