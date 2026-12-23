#pragma once

#include "ImGuiColorTextEdit/TextEditor.h"

class ImGuiColorTextEditUtilities final : public TextEditor
{
public:
	void ReplacePreservingView(std::string_view text);
};
