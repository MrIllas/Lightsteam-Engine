#define NOMINMAX
#include "NumberField.h"
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>

namespace
{
	constexpr double largest = 1e15; // Longer numbers use an exponent.
	constexpr double smallest = 1e-6; // Rotations often hold less than this instead of zero.

	std::string Print(const char* format, int digits, double value)
	{
		char text[64] = {};
		snprintf(text, sizeof(text), format, digits, value);
		return text;
	}

	ImGuiDataType Type(const float*)
	{
		return ImGuiDataType_Float;
	}

	ImGuiDataType Type(const double*)
	{
		return ImGuiDataType_Double;
	}

	bool SameValue(const std::string& text, float value)
	{
		return strtof(text.c_str(), nullptr) == value;
	}

	bool SameValue(const std::string& text, double value)
	{
		// Many doubles in assets were saved from a float.
		if (static_cast<double>(static_cast<float>(value)) == value)
			return SameValue(text, static_cast<float>(value));
		return std::abs(strtod(text.c_str(), nullptr) - value) <= std::abs(value) * 1e-12;
	}

	// The shortest format that writes the full value.
	template<typename T> std::string FullFormat(T value)
	{
		const double size = std::abs(static_cast<double>(value));
		if (size == 0)
			return "%.0f";
		if (size >= smallest && size < largest)
		{
			for (int digits = 0; digits <= 15; ++digits)
			{
				if (SameValue(Print("%.*f", digits, value), value))
					return "%." + std::to_string(digits) + "f";
			}
		}
		return sizeof(T) == sizeof(float) ? "%.9g" : "%.17g";
	}

	int Decimals(double step)
	{
		double scaled = std::abs(step);
		int digits = 0;
		while (digits < 9 && std::abs(scaled - std::round(scaled)) > scaled * 1e-3)
		{
			scaled *= 10;
			++digits;
		}
		return digits;
	}

	double Round(double value, int digits)
	{
		const double scale = std::pow(10., digits);
		if (std::abs(value) * scale >= largest)
			return value;
		return std::round(value * scale) / scale;
	}

	// Draws a field with the short text, or with the full value while the user types.
	template<typename T> bool Edit(ImGuiID id, T* value, const char* unit, bool input, const std::function<bool(const char*)>& draw)
	{
		const ImGuiContext& context = *ImGui::GetCurrentContext();
		// The last frame of typing may write the text to the value, so it needs the full value too.
		const bool active = input ? context.ActiveId == id || context.ActiveIdPreviousFrame == id : ImGui::TempInputIsActive(id);
		const bool typing = active || context.InputTextDeactivatedState.ID == id;
		const std::string full = FullFormat(*value);
		const std::string format = typing ? full : ImGui::NumberText(*value) + unit;
		const bool changed = draw(format.c_str());
		if (typing)
			return changed;

		// Typing has just started with the short text. Replace it, also for Escape.
		ImGuiInputTextState* state = ImGui::GetInputTextState(id);
		const bool started = input ? context.ActiveId == id : ImGui::TempInputIsActive(id);
		if (state && started)
		{
			char text[64] = {};
			const int length = snprintf(text, sizeof(text), full.c_str(), static_cast<double>(*value));
			state->TextToRevertTo.resize(length + 1);
			std::copy_n(text, length + 1, state->TextToRevertTo.Data);
			state->ReloadUserBufAndSelectAll();
		}
		return changed;
	}

	template<typename T> bool Drag(const char* label, T* value, float speed, T min, T max, const char* unit, ImGuiSliderFlags flags)
	{
		const T before = *value;
		const ImGuiID id = ImGui::GetID(label);
		const bool typing = ImGui::TempInputIsActive(id) || ImGui::GetCurrentContext()->InputTextDeactivatedState.ID == id;
		const bool changed = Edit(id, value, unit, false, [&](const char* format)
		{
			return ImGui::DragScalar(label, Type(value), value, speed, &min, &max, format, flags);
		});
		if (!changed || typing)
			return changed;
		// Alt drags in steps a hundred times smaller.
		*value = static_cast<T>(ImGui::RoundToStep(*value, ImGui::GetIO().KeyAlt ? speed * .01 : speed));
		if (min < max)
			*value = std::clamp(*value, min, max);
		return *value != before;
	}

	template<typename T> bool Slider(const char* label, T* value, T min, T max, const char* unit, ImGuiSliderFlags flags)
	{
		const T before = *value;
		const ImGuiID id = ImGui::GetID(label);
		const bool typing = ImGui::TempInputIsActive(id) || ImGui::GetCurrentContext()->InputTextDeactivatedState.ID == id;
		const bool changed = Edit(id, value, unit, false, [&](const char* format)
		{
			return ImGui::SliderScalar(label, Type(value), value, &min, &max, format, flags);
		});
		if (!changed || typing || min >= max)
			return changed;
		const double range = static_cast<double>(max) - static_cast<double>(min);
		const int digits = std::clamp(3 - static_cast<int>(std::floor(std::log10(range))), 3, 9);
		*value = std::clamp(static_cast<T>(Round(*value, digits)), min, max);
		return *value != before;
	}

	template<typename T> bool Input(const char* label, T* value, ImGuiInputTextFlags flags)
	{
		return Edit(ImGui::GetID(label), value, "", true, [&](const char* format)
		{
			return ImGui::InputScalar(label, Type(value), value, nullptr, nullptr, format, flags);
		});
	}

	// Lays out several fields in one row, with the same IDs as DragFloat3.
	bool Group(const char* label, int count, const std::function<bool(int)>& draw)
	{
		if (ImGui::GetCurrentWindow()->SkipItems)
			return false;
		const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
		bool changed = false;
		ImGui::BeginGroup();
		ImGui::PushID(label);
		ImGui::PushMultiItemsWidths(count, ImGui::CalcItemWidth());
		for (int i = 0; i < count; ++i)
		{
			ImGui::PushID(i);
			if (i > 0)
				ImGui::SameLine(0, gap);
			if (draw(i))
				changed = true;
			ImGui::PopID();
			ImGui::PopItemWidth();
		}
		ImGui::PopID();
		const char* end = ImGui::FindRenderedTextEnd(label);
		if (label != end)
		{
			ImGui::SameLine(0, gap);
			ImGui::TextEx(label, end);
		}
		ImGui::EndGroup();
		return changed;
	}
}

std::string ImGui::NumberText(double value)
{
	const double size = std::abs(value);
	if (!std::isfinite(value) || size >= largest)
		return Print("%.*g", 6, value);
	if (size < smallest)
		return "0";
	int digits = 2;
	// Slightly less than .01, which a float cannot hold exactly.
	if (size < .00995)
		digits = static_cast<int>(std::ceil(-std::log10(size))) + 1;
	std::string text = Print("%.*f", digits, value);
	text.erase(text.find_last_not_of('0') + 1);
	if (text.back() == '.')
		text.pop_back();
	return text;
}

double ImGui::RoundToStep(double value, double step)
{
	return Round(value, std::max(3, Decimals(step) + 1));
}

bool ImGui::DragNumber(const char* label, float* value, float speed, float min, float max, const char* unit, ImGuiSliderFlags flags)
{
	return Drag(label, value, speed, min, max, unit, flags);
}

bool ImGui::DragNumber(const char* label, double* value, float speed, double min, double max, const char* unit, ImGuiSliderFlags flags)
{
	return Drag(label, value, speed, min, max, unit, flags);
}

bool ImGui::DragNumbers(
	const char* label, float* values, int count, float speed, float min, float max, const char* unit, ImGuiSliderFlags flags)
{
	return Group(label, count, [&](int i)
	{
		return Drag("", values + i, speed, min, max, unit, flags);
	});
}

bool ImGui::SliderNumber(const char* label, float* value, float min, float max, const char* unit, ImGuiSliderFlags flags)
{
	return Slider(label, value, min, max, unit, flags);
}

bool ImGui::SliderNumber(const char* label, double* value, double min, double max, const char* unit, ImGuiSliderFlags flags)
{
	return Slider(label, value, min, max, unit, flags);
}

bool ImGui::InputNumber(const char* label, float* value, ImGuiInputTextFlags flags)
{
	return Input(label, value, flags);
}

bool ImGui::InputNumber(const char* label, double* value, ImGuiInputTextFlags flags)
{
	return Input(label, value, flags);
}

bool ImGui::InputNumbers(const char* label, float* values, int count, ImGuiInputTextFlags flags)
{
	return Group(label, count, [&](int i)
	{
		return Input("", values + i, flags);
	});
}
