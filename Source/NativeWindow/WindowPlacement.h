#pragma once

#include "../External/PugiXml/src/pugixml.hpp"
#include <SDL3/SDL.h>

struct WindowPlacement
{
	int width, height;
	bool maximized = false;
	int x = SDL_WINDOWPOS_CENTERED, y = SDL_WINDOWPOS_CENTERED;

	void Load(pugi::xml_node settings, int minWidth, int minHeight);

	void Capture(SDL_Window* window);

	static pugi::xml_attribute GetField(pugi::xml_node parent, const char* name, const char* key = "value");

	void Save(pugi::xml_node settings) const;
};
