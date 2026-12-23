#pragma once

#include <SDL3/SDL.h>
#include <memory>
#include <string>

namespace EditorLogo
{
	using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;

	Surface Load(const char* file);

	void SetWindowIcon(SDL_Window* window);
}
