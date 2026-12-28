#include "WindowCodeEditor.h"
#include "CurveEditor.h"
#include "InspectorReference.h"
#include "Resource.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

namespace ScriptUI
{
	using namespace Authoring;
	namespace
	{
		bool FieldControl(const char* label, const Json& shape, Json& value, const Json& objects, Inspector::ReferencePicker& picker)
		{
			bool changed = false;
			auto kind = shape.value("kind", "");
			if (kind == "collection")
			{
				auto count = value.is_array() ? value.size() : 0;
				bool expanded = ImGui::TreeNode("##list", "%s[%zu]", label[0] == '#' ? "" : label, count);
				ImGui::SameLine();
				if (ImGui::SmallButton("+"))
				{
					value.push_back(shape.at("element").at("initial"));
					changed = true;
				}
				ImGui::SameLine();
				if (ImGui::SmallButton("Null"))
				{
					value = nullptr;
					changed = true;
				}
				if (expanded)
				{
					for (int i = 0; value.is_array() && i < int(value.size()); ++i)
					{
						ImGui::PushID(i);
						bool remove = ImGui::SmallButton("-");
						ImGui::SameLine();
						changed |= FieldControl(std::to_string(i).c_str(), shape.at("element"), value[i], objects, picker);
						ImGui::PopID();
						if (remove)
						{
							value.erase(value.begin() + i);
							changed = true;
							break;
						}
					}
					ImGui::TreePop();
				}
			}
			else if (kind == "bool")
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
