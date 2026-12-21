#pragma once

#include <SDL3/SDL.h>
#include <memory>
#include <string>

namespace EditorLogo
{
    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;

    inline Surface load(const char* file)
    {
        const char* base = SDL_GetBasePath();
        const auto path = std::string(base ? base : "") + "Resources/icons/Logo/" + file;
        Surface image(SDL_LoadPNG(path.c_str()), SDL_DestroySurface);
        if (!image)
            SDL_Log("Could not load %s: %s", path.c_str(), SDL_GetError());
        return image;
    }

    inline void setWindowIcon(SDL_Window* window)
    {
        if (auto icon = load("logo.png"))
            SDL_SetWindowIcon(window, icon.get());
    }
}
