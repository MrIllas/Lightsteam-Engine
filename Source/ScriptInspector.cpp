#include "WindowCodeEditor.h"
#include "CurveEditor.h"
#include "InspectorComponents.h"
#include "Resource.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

namespace Inspector
{
	namespace
	{
		struct ArrayDrag
		{
			ImGuiID owner;
			size_t index;
			size_t count;
		};

		bool EditSize(const std::vector<Json*>& cells, size_t count, const Json& initial)
		{
			int requested = static_cast<int>(count);
			ImGui::SetNextItemWidth(5 * ImGui::GetFontSize());
			ImGui::PushItemFlag(ImGuiItemFlags_LiveEditOnInputScalar, false);
			const bool commit = ImGui::InputInt("##Size", &requested, 0, 0);
			ImGui::PopItemFlag();
			ImGui::SetItemTooltip("Resize when editing finishes");
			if (!commit || requested < 0 || size_t(requested) == count) return false;
			return ResizeCollection(cells, requested, initial);
		}
	}

	bool ResizeCollection(const std::vector<Json*>& cells, size_t count, const Json& initial)
	{
		if (cells.empty()) return false;
		const size_t previous = cells.front()->size();
		if (CollectionLengths(cells).different) return false;
		// Cap the growth of one edit, so a mistyped size cannot freeze the editor.
		count = (std::min)(count, previous + 65536);
		for (auto* cell : cells)
		{
			if (cell->is_null()) *cell = Json::array();
			cell->get_ref<Json::array_t&>().resize(count, initial);
		}
		return true;
	}

	bool MoveElement(const std::vector<Json*>& cells, size_t from, size_t to)
	{
		if (cells.empty() || from == to) return false;
		const size_t count = cells.front()->size();
		if (from >= count || to >= count) return false;
		if (CollectionLengths(cells).different) return false;
		for (auto* cell : cells)
		{
			auto start = cell->get_ref<Json::array_t&>().begin();
			if (from < to) std::rotate(start + from, start + from + 1, start + to + 1);
			else std::rotate(start + to, start + from, start + from + 1);
		}
		return true;
	}

	bool Objects::Collection(const Json& element, const std::vector<Json*>& cells)
	{
		auto& first = *cells.front();
		const size_t count = first.size();
		const auto [common, different] = CollectionLengths(cells);

		const auto owner = ImGui::GetID("##List");
		auto title = different ? std::to_string(common) + " shared" : std::to_string(count) + " items";
		if (!different && first.is_null()) title = "Null";
		const bool expanded = ImGui::TreeNodeEx("##List", ImGuiTreeNodeFlags_NoTreePushOnOpen, "%s", title.c_str());
		ImGui::BeginDisabled(different);
		const bool picked = panel.references.Collection(first, snapshot, element);
		ImGui::SameLine();
		const bool add = ImGui::SmallButton("Add");
		ImGui::SetItemTooltip("Add element");
		ImGui::SameLine();
		const bool clear = ImGui::SmallButton("Null");
		ImGui::SetItemTooltip("Set collection to null");
		ImGui::EndDisabled();
		if (picked)
		{
			for (size_t index = 1; index < cells.size(); ++index)
			{
				for (size_t i = count; i < first.size(); ++i) cells[index]->push_back(first.at(i));
			}
			return true;
		}
		if (add) return ResizeCollection(cells, count + 1, element.at("initial"));
		if (clear)
		{
			for (auto* cell : cells) *cell = nullptr;
			return true;
		}
		if (!expanded) return false;
		if (different)
		{
			ImGui::TextWrapped("Lengths differ. Only shared indices are editable.");
		}
		else
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("Size");
			ImGui::SameLine();
			if (EditSize(cells, count, element.at("initial"))) return true;
		}
		const bool nested = element.value("kind", "") == "collection";
		bool changed = false;
		std::vector<Json*> items(cells.size());
		for (size_t i = 0; i < common; ++i)
		{
			ImGui::PushID(static_cast<int>(i));
			ImGui::BeginGroup();
			ImGui::BeginDisabled(different);
			const bool remove = ImGui::SmallButton("-");
			ImGui::SetItemTooltip("Remove element");
			ImGui::SameLine();
			ImGui::SmallButton(std::to_string(i).c_str());
			ImGui::SetItemTooltip("Drag to reorder");
			if (!different && ImGui::BeginDragDropSource())
			{
				const ArrayDrag drag{owner, i, count};
				ImGui::SetDragDropPayload("InspectorArrayElement", &drag, sizeof(drag));
				ImGui::Text("Move element %zu", i);
				ImGui::EndDragDropSource();
			}
			ImGui::EndDisabled();
			if (!nested) ImGui::SameLine();
			for (size_t j = 0; j < cells.size(); ++j) items[j] = &cells[j]->at(i);
			changed |= Control("", element, items, 0);
			ImGui::EndGroup();
			size_t from = i;
			if (!different && ImGui::BeginDragDropTarget())
			{
				if (const auto* payload = ImGui::AcceptDragDropPayload("InspectorArrayElement"))
				{
					const auto& drag = *static_cast<const ArrayDrag*>(payload->Data);
					if (drag.owner == owner && drag.count == count && drag.index < count) from = drag.index;
				}
				ImGui::EndDragDropTarget();
			}
			ImGui::PopID();
			if (from != i) return MoveElement(cells, from, i);
			if (remove)
			{
				for (auto* cell : cells) cell->erase(i);
				return true;
			}
		}
		return changed;
	}
}

namespace ScriptUI
{
	using namespace Authoring;
	namespace
	{
		bool FieldControl(const char* label, const Json& shape, Json& value, const Json& objects, Inspector::ReferencePicker& picker)
		{
			bool changed = false;
			auto kind = shape.value("kind", "");
			if (kind == "bool")
			{
				bool v = value;
				if (ImGui::Checkbox(label, &v))
				{
					value = v;
					changed = true;
				}
			}
			else if (kind == "number")
			{
				bool slider = shape.value("range", false);
				if (!shape.value("integral", false))
				{
					double n = value, lo = shape.value("min", 0.), hi = shape.value("max", 0.);
					changed = slider ? ImGui::SliderScalar(label, ImGuiDataType_Double, &n, &lo, &hi, "%.3f", ImGuiSliderFlags_AlwaysClamp) : ImGui::InputScalar(label, ImGuiDataType_Double, &n);
					if (changed) value = n;
				}
				else if (shape.at("name") == "UInt64" && !slider)
				{
					uint64_t n = value;
					if (ImGui::InputScalar(label, ImGuiDataType_U64, &n))
					{
						value = n;
						changed = true;
					}
				}
				else
				{
					int64_t n = value, lo = shape.value("min", int64_t(0)), hi = shape.value("max", int64_t(0));
					changed = slider ? ImGui::SliderScalar(label, ImGuiDataType_S64, &n, &lo, &hi, nullptr, ImGuiSliderFlags_AlwaysClamp) : ImGui::InputScalar(label, ImGuiDataType_S64, &n);
					if (changed) value = n;
				}
			}
			else if (kind == "string")
			{
				std::string v = value.is_string() ? value.get<std::string>() : "";
				ImGui::SetNextItemWidth((std::max)(40.f,ImGui::GetContentRegionAvail().x-ImGui::CalcTextSize("Null").x-24));
				if (ImGui::InputText(label, &v))
				{
					value = v;
					changed = true;
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("Null"))
				{
					value = nullptr;
					changed = true;
				}
			}
			else if (kind == "enum")
			{
				if (ImGui::BeginCombo(label, value.get<std::string>().c_str()))
				{
					for (auto& choice : shape.at("choices"))
					{
						if (ImGui::Selectable(choice.get<std::string>().c_str(), choice == value))
						{
							value = choice;
							changed = true;
						}
					}
					ImGui::EndCombo();
				}
			}
			else if (kind == "group")
			{
				if (ImGui::TreeNode(label))
				{
					for (auto& [name, part] : shape.at("parts").items())
					{
						changed |= FieldControl(name.c_str(), part, value.at(name), objects, picker);
					}
					ImGui::TreePop();
				}
			}
			else if (kind == "curve") changed = CurveEditor::Field(label, shape, value);
			else if (kind == "vector" && shape.value("integral", false))
			{
				std::vector<int> v;
				for (auto& a : shape.at("axes"))
				{
					v.push_back(value.at(a.get<std::string>()));
				}
				changed = ImGui::DragScalarN(label, ImGuiDataType_S32, v.data(), int(v.size()), .1f);
				for (size_t i = 0; changed && i < v.size(); ++i)
				{
					value[shape.at("axes").at(i).get<std::string>()] = v[i];
				}
			}
			else if (kind == "vector")
			{
				float v[4]{};
				auto& axes = shape.at("axes");
				int i = 0;
				for (auto& a : axes)
				{
					v[i++] = value.at(a.get<std::string>());
				}
				changed = shape.at("name") == "Color" ? ImGui::ColorEdit4(label, v) : ImGui::DragScalarN(label, ImGuiDataType_Float, v, i, .02f);
				i = 0;
				if (changed)
				{
					for (auto& a : axes)
					{
						value[a.get<std::string>()] = v[i++];
					}
				}
			}
			else if (kind == "unsupported") ImGui::TextDisabled("%s  Unsupported %s", label, shape.value("type", "").c_str());
			else
			{
				auto id = value.is_string() ? value.get<std::string>() : "";
				const auto type = shape.value("type", "");
				const bool mixed = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_MixedValue) != 0;
				if (kind == "resource")
					changed = picker.Asset(label, id, ResourceType(type), mixed);
				else
					changed = picker.Scene(label, id, objects, kind, type, mixed);
				if (changed) value = id.empty() ? Json(nullptr) : Json(id);
			}
			return changed;
		}
	}
	bool Property(const Json& shape, Json& value, const Json& objects, Inspector::ReferencePicker& picker)
	{
		return FieldControl("##Value", shape, value, objects, picker);
	}
}
