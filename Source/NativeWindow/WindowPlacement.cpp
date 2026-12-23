#include "WindowPlacement.h"

void WindowPlacement::Load(pugi::xml_node settings, int minWidth, int minHeight)
{
	auto size = settings.child("Resolution");
	width = SDL_max(minWidth, size.attribute("Width").as_int(width));
	height = SDL_max(minHeight, size.attribute("Height").as_int(height));
	maximized = settings.child("Maximized").attribute("value").as_bool();
}

void WindowPlacement::Capture(SDL_Window* window)
{
	// Keep the normal size for Restore Down, including across fullscreen sessions.
	const auto flags = SDL_GetWindowFlags(window);
	if (flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_FULLSCREEN)) return;
	maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
	if (!maximized) SDL_GetWindowSize(window, &width, &height);
}

pugi::xml_attribute WindowPlacement::GetField(pugi::xml_node parent, const char* name, const char* key)
{
	auto node = parent.child(name);
	if (!node) node = parent.append_child(name);
	auto attr = node.attribute(key);
	return attr ? attr : node.append_attribute(key);
}

void WindowPlacement::Save(pugi::xml_node settings) const
{
	GetField(settings, "Resolution", "Width") = width;
	GetField(settings, "Resolution", "Height") = height;
	GetField(settings, "Maximized") = maximized;
}
