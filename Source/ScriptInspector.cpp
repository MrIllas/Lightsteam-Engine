#include "WindowCodeEditor.h"
#include "Tools/NlohmannUtilities.h"
#include "CurveEditor.h"
#include "InspectorComponents.h"
#include "Resource.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include "NumberField.h"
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
			if (!commit || requested < 0 || size_t(requested) == count)
				return false;
			return ResizeCollection(cells, requested, initial);
		}
	}

	bool ResizeCollection(const std::vector<Json*>& cells, size_t count, const Json& initial)
	{
		if (cells.empty())
			return false;
		const size_t previous = cells.front()->size();
		if (CollectionLengths(cells).different)
			return false;
		// Cap the growth of one edit, so a mistyped size cannot freeze the editor.
		count = (std::min)(count, previous + 65536);
		for (nlohmann::ordered_json* cell : cells)
		{
			if (cell->is_null())
				*cell = Json::array();
			cell->get_ref<Json::array_t&>().resize(count, initial);
		}
		return true;
	}

	bool MoveElement(const std::vector<Json*>& cells, size_t from, size_t to)
	{
		if (cells.empty() || from == to)
			return false;
		const size_t count = cells.front()->size();
		if (from >= count || to >= count)
			return false;
		if (CollectionLengths(cells).different)
			return false;
		for (nlohmann::ordered_json* cell : cells)
		{
			std::vector<nlohmann::ordered_json>::iterator start = cell->get_ref<Json::array_t&>().begin();
			if (from < to)
				std::rotate(start + from, start + from + 1, start + to + 1);
			else
				std::rotate(start + to, start + from, start + from + 1);
		}
		return true;
	}

	bool Objects::Collection(const Json& element, const std::vector<Json*>& cells)
	{
		nlohmann::ordered_json& first = *cells.front();
		const size_t count = first.size();
		const CollectionLengths lengths(cells);
		const size_t common = lengths.common;
		const bool different = lengths.different;

		const ImGuiID owner = ImGui::GetID("##List");
		std::string title = different ? std::to_string(common) + " shared" : std::to_string(count) + " items";
		if (!different && first.is_null())
			title = "Null";
		const bool expanded = ImGui::TreeNodeEx("##List", ImGuiTreeNodeFlags_NoTreePushOnOpen, "%s", title.c_str());
		ImGui::BeginDisabled(different);
		const bool picked = CollectionField(first, snapshot, element);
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
				for (size_t i = count; i < first.size(); ++i)
					cells[index]->push_back(first.at(i));
			}
			return true;
		}
		if (add)
			return ResizeCollection(cells, count + 1, element.at("initial"));
		if (clear)
		{
			for (nlohmann::ordered_json* cell : cells)
				*cell = nullptr;
			return true;
		}
		if (!expanded)
			return false;
		if (different)
		{
			ImGui::TextWrapped("Lengths differ. Only shared indices are editable.");
		}
		else
		{
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("Size");
			ImGui::SameLine();
			if (EditSize(cells, count, element.at("initial")))
				return true;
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
			if (!nested)
				ImGui::SameLine();
			for (size_t j = 0; j < cells.size(); ++j)
				items[j] = &cells[j]->at(i);
			changed |= Control("", element, items, 0);
			ImGui::EndGroup();
			size_t from = i;
			if (!different && ImGui::BeginDragDropTarget())
			{
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("InspectorArrayElement"))
				{
					const Inspector::ArrayDrag& drag = *static_cast<const ArrayDrag*>(payload->Data);
					if (drag.owner == owner && drag.count == count && drag.index < count)
						from = drag.index;
				}
				ImGui::EndDragDropTarget();
			}
			ImGui::PopID();
			if (from != i)
				return MoveElement(cells, from, i);
			if (remove)
			{
				for (nlohmann::ordered_json* cell : cells)
					cell->erase(i);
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
		bool FieldControl(const char* label, const Json& shape, Json& value, const Json& objects)
		{
			bool changed = false;
			std::string kind = shape.value("kind", "");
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
					changed = slider ? ImGui::SliderNumber(label, &n, lo, hi, "", ImGuiSliderFlags_AlwaysClamp) : ImGui::InputNumber(label, &n);
					if (changed)
						value = n;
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
					changed = slider ? ImGui::SliderScalar(label, ImGuiDataType_S64, &n, &lo, &hi, nullptr, ImGuiSliderFlags_AlwaysClamp)
									 : ImGui::InputScalar(label, ImGuiDataType_S64, &n);
					if (changed)
						value = n;
				}
			}
			else if (kind == "string")
			{
				std::string v = value.is_string() ? value.get<std::string>() : "";
				ImGui::SetNextItemWidth((std::max)(40.f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("Null").x - 24));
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
					for (const nlohmann::ordered_json& choice : shape.at("choices"))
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
					for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : shape.at("parts").items())
					{
						const std::string& name = nameEntry.key();
						const nlohmann::ordered_json& part = nameEntry.value();
						changed |= FieldControl(name.c_str(), part, value.at(name), objects);
					}
					ImGui::TreePop();
				}
			}
			else if (kind == "curve")
				changed = CurveEditor::Field(label, shape, value);
			else if (kind == "vector" && shape.value("integral", false))
			{
				std::vector<int> v;
				for (const nlohmann::ordered_json& a : shape.at("axes"))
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
				const nlohmann::ordered_json& axes = shape.at("axes");
				int i = 0;
				for (const nlohmann::ordered_json& a : axes)
				{
					v[i++] = value.at(a.get<std::string>());
				}
				changed = shape.at("name") == "Color" ? ImGui::ColorEdit4(label, v) : ImGui::DragNumbers(label, v, i, .02f);
				i = 0;
				if (changed)
				{
					for (const nlohmann::ordered_json& a : axes)
					{
						value[a.get<std::string>()] = v[i++];
					}
				}
			}
			else if (kind == "unsupported")
				ImGui::TextDisabled("%s  Unsupported %s", label, shape.value("type", "").c_str());
			else
			{
				std::string id = value.is_string() ? value.get<std::string>() : "";
				const std::string type = shape.value("type", "");
				const bool mixed = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_MixedValue) != 0;
				if (kind == "resource")
					changed = Inspector::AssetField(label, id, ResourceType(type), mixed);
				else
					changed = Inspector::SceneField(label, id, objects, kind, type, mixed);
				if (changed)
					value = id.empty() ? Json(nullptr) : Json(id);
			}
			return changed;
		}
	}
	bool Property(const Json& shape, Json& value, const Json& objects)
	{
		return FieldControl("##Value", shape, value, objects);
	}
}
