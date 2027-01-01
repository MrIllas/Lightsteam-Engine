#pragma once

#include <SDL3/SDL.h>
#include <Windows.h>
#include <optional>
#include <string_view>

class EditorTitleBar
{
public:
	enum class Host
	{
		Main,
		Dockable
	};

	enum class Action
	{
		None,
		RestoreFullscreen,
		Options,
		Close
	};

	explicit EditorTitleBar(Host host = Host::Main);
	~EditorTitleBar();
	EditorTitleBar(const EditorTitleBar&) = delete;
	EditorTitleBar& operator=(const EditorTitleBar&) = delete;

	void Attach(SDL_Window* target);
	void Detach();
	bool Begin();
	Action End(std::string_view title);
	std::optional<SDL_Point> TakeDrop();

	static float Height();

private:
	static SDL_HitTestResult SDLCALL HitTest(SDL_Window* window, const SDL_Point* point, void* data);
	static LRESULT CALLBACK WatchMove(HWND handle, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data);

	Host host;
	SDL_WindowID windowId = 0;
	SDL_Rect caption{};
	bool moving = false;
	std::optional<SDL_Point> drop;
};
