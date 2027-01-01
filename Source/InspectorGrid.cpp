#include "InspectorGrid.h"
#include "GameConfig.h"
#include "Tools/NlohmannUtilities.h"
#include "NumberField.h"
#include "InspectorComponents.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>

namespace Inspector
{
	bool Match(const std::string& text, const std::string& filter)
	{
		const char* term = filter.c_str();
		while (*term)
		{
			while (std::isspace(static_cast<unsigned char>(*term)))
				++term;
			const char* end = term;
			while (*end && !std::isspace(static_cast<unsigned char>(*end)))
				++end;
			if (term != end && !ImStristr(text.c_str(), nullptr, term, end))
				return false;
			term = end;
		}
		return true;
	}

	std::string Label(const std::string& key)
	{
		std::string name;
		for (unsigned char c : key)
		{
			if (c == '_')
				c = ' ';
			if (std::isupper(c) && !name.empty() && std::islower((unsigned char)name.back()))
				name += ' ';
			name += char(name.empty() ? std::toupper(c) : c);
		}
		return name;
	}

	bool Toggle(const char* label, bool& value, bool mixed)
	{
		ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
		if (mixed)
			value = false;
		bool changed = ImGui::Checkbox(label, &value);
		ImGui::PopItemFlag();
		return changed;
	}

	bool LayerMask(Json& value, const GameConfig* config, bool mixed)
	{
		unsigned bits = value.get<int>();
		const char* preview = "Custom";
		if (mixed)
			preview = "-";
		else if (bits == 0)
			preview = "Nothing";
		else if (bits == ~0u)
			preview = "Everything";
		else if (config && std::has_single_bit(bits))
		{
			const std::string& name = config->layers[std::countr_zero(bits)];
			if (!name.empty())
				preview = name.c_str();
		}
		if (!ImGui::BeginCombo("##Mask", preview))
			return false;

		bool changed = false;
		if (ImGui::Selectable("Everything", !mixed && bits == ~0u))
		{
			bits = ~0u;
			changed = true;
		}
		if (ImGui::Selectable("Nothing", !mixed && bits == 0))
		{
			bits = 0;
			changed = true;
		}
		ImGui::Separator();
		for (int i = 0; i < 32; ++i)
		{
			std::string label = std::to_string(i);
			if (config)
				label += "  " + config->layers[i];
			if (ImGui::Selectable(label.c_str(), (bits & (1u << i)) != 0, ImGuiSelectableFlags_NoAutoClosePopups))
			{
				bits ^= 1u << i;
				changed = true;
			}
		}
		ImGui::EndCombo();
		if (changed)
			value = int(bits);
		return changed;
	}

	Row::Row(const std::string& name, float& column, bool overridden, bool numeric, bool stacked, bool link)
	{
		ImGui::PushID(name.c_str());
		const float width = ImGui::GetContentRegionAvail().x;
		stacked |= width < ImGui::GetFontSize() * 10;
		const float x = stacked ? width : (std::max)(16.f, width * std::clamp(column, .22f, .68f));
		const float height = ImGui::GetFrameHeight();
		ImVec2 p = ImGui::GetCursorScreenPos();
		left = p.x;
		right = p.x + width;
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const bool pressed = ImGui::InvisibleButton("##Label", {(std::max)(1.f, x - 4), height});
		clicked = link && pressed && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left);
		bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
		context = hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right);
		if (numeric && (hovered || ImGui::IsItemActive()))
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
		if (link && hovered && !ImGui::IsItemActive())
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		if (numeric && ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
			drag = ImGui::GetIO().MouseDelta.x;
		if (overridden)
			draw->AddRectFilled(p, {p.x + 3, p.y + height}, ImGui::GetColorU32(ImGuiCol_PlotHistogram));
		const ImVec2 size = ImGui::CalcTextSize(name.c_str());
		if (hovered && link)
			ImGui::SetTooltip("Open %s", name.c_str());
		else if (hovered && size.x > x - 12)
			ImGui::SetTooltip("%s", name.c_str());
		draw->PushClipRect(p, {p.x + x - 4, p.y + height}, true);
		draw->AddText(
			{p.x + 7, p.y + (height - size.y) * .5f}, ImGui::GetColorU32(link && hovered ? ImGuiCol_TextLink : ImGuiCol_Text), name.c_str());
		draw->PopClipRect();
		draw->AddLine({p.x, p.y + height}, {p.x + width, p.y + height}, ImGui::GetColorU32(ImGuiCol_Border, .55f));
		if (stacked)
		{
			ImGui::PushItemWidth(-FLT_MIN);
			return;
		}
		ImGui::SameLine(0, 0);
		ImGui::InvisibleButton("##Divider", {7, height});
		const bool resize = ImGui::IsItemActive() || ImGui::IsItemHovered();
		if (resize)
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
		if (ImGui::IsItemActive() && width > 1)
			column = std::clamp((ImGui::GetIO().MousePos.x - p.x) / width, .22f, .68f);
		draw->AddLine({p.x + x, p.y}, {p.x + x, p.y + height}, ImGui::GetColorU32(resize ? ImGuiCol_SeparatorActive : ImGuiCol_Border));
		ImGui::SameLine(0, 1);
		ImGui::PushItemWidth(-FLT_MIN);
	}

	void Row::Navigate(Objects& view, const Section& part, const std::string& key)
	{
		if (clicked)
			view.VisitField(part, key);
		const float strength = view.Highlight(part, key);
		if (strength <= 0)
			return;
		const float y = ImGui::GetItemRectMin().y;
		const ImVec4 color(1.f, .48f, .16f, .42f * strength);
		ImGui::GetWindowDrawList()->AddRectFilled({left, y}, {right, y + ImGui::GetFrameHeight()}, ImGui::GetColorU32(color));
	}

	Row::~Row()
	{
		ImGui::PopItemWidth();
		ImGui::PopID();
	}

	bool Number(
		const std::vector<Json*>& cells, float delta, double lo, double hi, double step, const std::string& unit, bool integer, bool slider)
	{
		nlohmann::ordered_json& first = *cells.front();
		bool mixed = std::ranges::any_of(cells, [&](nlohmann::ordered_json* other)
		{
			return *other != first;
		});
		double before = first.get<double>();
		double next = before;
		const std::string whole = "%.0f" + unit;
		ImGuiIO& io = ImGui::GetIO();
		const bool click = io.ConfigDragClickToInputText;
		io.ConfigDragClickToInputText = true;
		ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
		const bool typing = ImGui::TempInputIsActive(ImGui::GetID("##Value"));
		bool changed = false;
		if (slider && integer)
		{
			changed = ImGui::SliderScalar("##Value", ImGuiDataType_Double, &next, &lo, &hi, whole.c_str(), ImGuiSliderFlags_AlwaysClamp);
		}
		else if (slider)
			changed = ImGui::SliderNumber("##Value", &next, lo, hi, unit.c_str(), ImGuiSliderFlags_AlwaysClamp);
		else if (integer)
		{
			changed =
				ImGui::DragScalar("##Value", ImGuiDataType_Double, &next, float(step), &lo, &hi, whole.c_str(), ImGuiSliderFlags_AlwaysClamp);
		}
		else
			changed = ImGui::DragNumber("##Value", &next, float(step), lo, hi, unit.c_str(), ImGuiSliderFlags_AlwaysClamp);
		ImGui::PopItemFlag();
		io.ConfigDragClickToInputText = click;
		if (!changed && delta == 0)
			return false;
		if (delta)
			next = ImGui::RoundToStep(before + delta * step, step);
		if (!std::isfinite(next))
			return false;
		for (nlohmann::ordered_json* cell : cells)
		{
			const double old = cell->get<double>();
			const double n = std::clamp(typing || old == before ? next : old + (next - before), lo, hi);
			*cell = integer ? Json(std::llround(n)) : Json(n);
		}
		return true;
	}

	bool Vector(const std::vector<Json*>& values, const std::vector<std::string>& axes, float delta, bool integer, double minimum,
		double maximum, double step)
	{
		bool changed = false;
		const float width = (ImGui::GetContentRegionAvail().x + 2) / axes.size() - 2;
		const ImVec4 colors[] = {{.92f, .37f, .33f, 1}, {.29f, .74f, .43f, 1}, {.32f, .59f, .94f, 1}, {.68f, .57f, .86f, 1}};
		for (size_t i = 0; i < axes.size(); ++i)
		{
			if (i)
				ImGui::SameLine(0, 2);
			ImGui::PushID(int(i));
			float d = delta;
			const float label = ImGui::GetFontSize() + 1;
			if (width > label + 24)
			{
				ImVec2 p = ImGui::GetCursorScreenPos();
				ImGui::InvisibleButton("##Axis", {label - 2, ImGui::GetFrameHeight()});
				ImGui::GetWindowDrawList()->AddText(
					{p.x + 1, p.y + ImGui::GetStyle().FramePadding.y}, ImGui::GetColorU32(colors[i % 4]), axes[i].c_str());
				if (ImGui::IsItemHovered() || ImGui::IsItemActive())
					ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
				if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
					d = ImGui::GetIO().MouseDelta.x;
				ImGui::SameLine(0, 2);
				ImGui::SetNextItemWidth((std::max)(1.f, width - label));
			}
			else
				ImGui::SetNextItemWidth((std::max)(1.f, width));
			std::vector<Json*> cells;
			for (nlohmann::ordered_json* item : values)
				cells.push_back(item->is_array() ? &item->at(i) : &item->at(axes[i]));
			changed |= Number(cells, d, minimum, integer ? 2147483647. : maximum, integer ? 1 : step, {}, integer);
			ImGui::PopID();
		}
		return changed;
	}

	CollectionLengths::CollectionLengths(const std::vector<Json*>& cells)
	{
		if (cells.empty())
			return;
		common = cells.front()->size();
		for (const nlohmann::ordered_json* cell : cells)
		{
			different |= cell->size() != common;
			common = (std::min)(common, cell->size());
		}
	}

	void Merge(Json& target, const Json& before, const Json& after)
	{
		if (before == after)
			return;
		if (before.is_object() && after.is_object() && target.is_object())
		{
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : after.items())
			{
				const std::string& key = keyEntry.key();
				const nlohmann::ordered_json& value = keyEntry.value();
				if (before.contains(key) && target.contains(key))
					Merge(target[key], before.at(key), value);
				else
					target[key] = value;
			}
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : before.items())
			{
				const std::string& key = keyEntry.key();
				if (!after.contains(key))
					target.erase(key);
			}
		}
		else if (before.is_array() && after.is_array() && target.is_array() && before.size() == after.size() && before.size() == target.size())
		{
			for (size_t i = 0; i < after.size(); ++i)
				Merge(target[i], before.at(i), after.at(i));
		}
		else
			target = after;
	}
} // namespace Inspector
