#pragma once
#include "EmberChat.h"
#include "ImGui/imgui.h"
#include <functional>

// The composer's context popup. Shows what fills the model's window and sets the auto-compact threshold.
class EmberContextPanel
{
public:
	// Draws the usage text at position. Clicking it opens the popup above.
	void Draw(ModuleAI& ai, const Ember::Conversation& chat, ImVec2 position, float width);

	std::function<void()> configure;

private:
	bool DrawUsage(const Ember::Conversation& chat, uint64_t window, ImVec2 position, float width) const;
	void DrawPopup(ModuleAI& ai, const Ember::Conversation& chat);
	void DrawThreshold(ModuleAI& ai);

	std::string error;
};
