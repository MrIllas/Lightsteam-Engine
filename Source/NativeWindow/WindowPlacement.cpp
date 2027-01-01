#include "WindowPlacement.h"

void WindowPlacement::Load(pugi::xml_node settings, int minWidth, int minHeight)
{
	pugi::xml_node size = settings.child("Resolution");
	width = SDL_max(minWidth, size.attribute("Width").as_int(width));
	height = SDL_max(minHeight, size.attribute("Height").as_int(height));
	maximized = settings.child("Maximized").attribute("value").as_bool();
	x = size.attribute("X").as_int(SDL_WINDOWPOS_CENTERED);
	y = size.attribute("Y").as_int(SDL_WINDOWPOS_CENTERED);
	if (!SDL_WINDOWPOS_ISCENTERED(x))
	{
		const SDL_Point point{x + width / 2, y + 16};
		SDL_Rect work{};
		if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForPoint(&point), &work) || !SDL_PointInRect(&point, &work))
		{
			x = y = SDL_WINDOWPOS_CENTERED;
		}
	}
}

void WindowPlacement::Capture(SDL_Window* window)
{
	// Keep the normal size for Restore Down, including across fullscreen sessions.
	const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
	if (flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_FULLSCREEN))
		return;
	maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
	if (!maximized)
	{
		SDL_GetWindowSize(window, &width, &height);
		SDL_GetWindowPosition(window, &x, &y);
	}
}

pugi::xml_attribute WindowPlacement::GetField(pugi::xml_node parent, const char* name, const char* key)
{
	pugi::xml_node node = parent.child(name);
	if (!node)
		node = parent.append_child(name);
	pugi::xml_attribute attr = node.attribute(key);
	return attr ? attr : node.append_attribute(key);
}

void WindowPlacement::Save(pugi::xml_node settings) const
{
	GetField(settings, "Resolution", "Width") = width;
	GetField(settings, "Resolution", "Height") = height;
	GetField(settings, "Resolution", "X") = x;
	GetField(settings, "Resolution", "Y") = y;
	GetField(settings, "Maximized") = maximized;
}
