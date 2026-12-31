#pragma once
// Add all new ImGui functionality here. Keep the third-party ImGui sources unchanged.
#include "ImGui/imgui.h"
#include "ImGui/imgui_internal.h"

#include <Windows.h>
#include <string>
#include "RenderProfile.h"


namespace ImGui
{
	using LabelIconProvider = ImTextureID (*)(void*, const char*);

	void SetLabelIconProvider(void* data, LabelIconProvider provider);

	ImTextureID GetLabelIcon(const char* label);

	bool GraphicsPipelineCombo(const char* label, GraphicsPipeline& pipeline);

	ImU32 DrawToggleFrame(const ImRect& bounds, bool selected, bool hovered, bool held);
	bool ToggleButton(const char* label, bool selected, ImTextureID icon = ImTextureID_Invalid, float padding = 0.f);

	// Dock a window that has no saved layout next to the Scene or Game.
	void DockBesideScene(const char* name);
	bool IconButton(const char* label, const char* tooltip = nullptr);
	// A text field with a search icon inside it.
	bool SearchField(const char* label, std::string* text, ImGuiInputTextFlags flags = 0);
	float HierarchyIndent();
	void DrawHierarchyGuides(ImVec2 pos, int depth);
	void DrawHierarchyArrow(ImVec2 pos, ImU32 tint, bool open);

	void EmptyWindowOptions();
	bool WindowTabButton(const char* id, const char* icon, const char* fallback, float right);

	void AddUnderLine(ImColor col);

	void TextURL(const char* name, const char* url, uint8_t sameLineBefore = 0, uint8_t sameLineAfter = 0);


	/*
		Method from the own ImGui creator
		https://github.com/ocornut/imgui/issues/319#issuecomment-147364392
	*/
	void DrawSplitter(int splitVertically, float thickness, float* size0, float* size1, float minSize0, float minSize1);
}
