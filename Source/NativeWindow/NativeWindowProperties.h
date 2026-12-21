#pragma once

#include <SDL3/SDL.h>
#include <string>

struct NativeWindowProperties
{
public:
	std::string title;
	int x, y, w, h;
	int wMin, hMin;
	int wMax, hMax;
	SDL_WindowFlags flags;
	float ccR, ccG, ccB;
	float brightness;

	NativeWindowProperties();

	static NativeWindowProperties* Instance();

	static void Delete();

	void ToggleBorderless();
	void ToggleFullscreen();
	void ToggleResizable();
	void ToggleFullscreenDesktop();

	// Native SDL window used for rendering.
	SDL_Window* window = nullptr;

	bool fullScreenDesktop = false;
	bool fullscreen = false;
	bool resizable = false;
	bool borderless = false;
	bool maximized = false;

private:
	static NativeWindowProperties* nativeWindowProps;
};
