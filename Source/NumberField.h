#pragma once

#include <ImGui/imgui.h>
#include <string>

// Decimal fields that show up to two decimals. They edit the full value and never round it to the text on screen.
// Use them instead of DragFloat, SliderFloat and InputFloat. A unit is plain text such as " m".
namespace ImGui
{
	// A value too small for two decimals shows the digits it needs.
	std::string NumberText(double value);

	// Removes the noise of a drag. Keeps at least one digit more than the step has.
	double RoundToStep(double value, double step);

	// Equal limits mean no limits.
	bool DragNumber(const char* label, float* value, float speed = 1.f, float min = 0.f, float max = 0.f,
		const char* unit = "", ImGuiSliderFlags flags = 0);
	bool DragNumber(const char* label, double* value, float speed, double min, double max,
		const char* unit = "", ImGuiSliderFlags flags = 0);
	bool DragNumbers(const char* label, float* values, int count, float speed = 1.f, float min = 0.f, float max = 0.f,
		const char* unit = "", ImGuiSliderFlags flags = 0);

	bool SliderNumber(const char* label, float* value, float min, float max, const char* unit = "", ImGuiSliderFlags flags = 0);
	bool SliderNumber(const char* label, double* value, double min, double max, const char* unit = "", ImGuiSliderFlags flags = 0);

	bool InputNumber(const char* label, float* value, ImGuiInputTextFlags flags = 0);
	bool InputNumber(const char* label, double* value, ImGuiInputTextFlags flags = 0);
	bool InputNumbers(const char* label, float* values, int count, ImGuiInputTextFlags flags = 0);
}
