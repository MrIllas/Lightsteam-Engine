#pragma once

#include "ImGui/imgui.h"

class WindowAIChat;
class WindowConsole;

class EditorOverlays
{
public:
	enum class Tool
	{
		None,
		Find,
		Inspector,
		Ember,
		Library
	};

	Tool Radial(bool allowOpen, bool find, bool inspector, bool emberOpen, bool library, WindowAIChat& chat, bool importing);
	bool RadialOpen() const;
	void Console(WindowConsole& console, float topInset, float rightInset = 0.f);
	bool EmberNotice(WindowAIChat& chat, float topInset, float rightInset = 0.f);
	// Ember and its workers at the end of the toolbar row. Returns true when the user opens the chat.
	bool EmberWork(WindowAIChat& chat, float width, float rightInset);

private:
	int OverlayFlags() const;
	bool radialOpen = false;
	bool holding = false;
	double pressedAt = 0;
	ImVec2 anchor;
};
