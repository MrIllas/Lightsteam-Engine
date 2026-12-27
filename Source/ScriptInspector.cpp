#include "Application.h"
#include "WindowCodeEditor.h"
#include "CurveEditor.h"
#include "ComponentScript.h"
#include "ScriptRuntime.h"
#include "ModuleScene.h"
#include "ModuleResources.h"
#include "GameObject.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

namespace ScriptUI
{
	using namespace Authoring;
	namespace
	{
		void Options(const Json& shape, const Json& objects, std::map<std::string, std::string>& items)
		{
			auto kind = shape.value("kind", "");
			auto type = shape.value("type", "");
			if (kind == "resource")
			{
				for (auto& a : GetProject().Assets())
				{
					if (a.at("type") == RESOURCE_TYPE::SCRIPT || IsEditorDocument(a.at("type").get<RESOURCE_TYPE>()) ||
						(type == "Lightsteam.Texture" && a.at("type") != RESOURCE_TYPE::TEXTURE && a.at("type") != RESOURCE_TYPE::RENDER_TEXTURE) ||
						(type == "Lightsteam.AudioClip" && a.at("type") != RESOURCE_TYPE::AUDIO_CLIP) ||
						(type == "Lightsteam.AudioPlaylist" && a.at("type") != RESOURCE_TYPE::AUDIO_PLAYLIST) ||
						(type == "Lightsteam.RenderTexture" && a.at("type") != RESOURCE_TYPE::RENDER_TEXTURE) ||
						(type == "Lightsteam.Skybox" && a.at("type") != RESOURCE_TYPE::SKYBOX) ||
						(type == "Lightsteam.RenderingProfile" && a.at("type") != RESOURCE_TYPE::RENDER_PROFILE) ||
						(type == "Lightsteam.Shader" && a.at("type") != RESOURCE_TYPE::SHADER) ||
						(type == "Lightsteam.Material" && a.at("type") != RESOURCE_TYPE::MATERIAL) ||
						(type == "Lightsteam.Prefab" && a.at("type") != RESOURCE_TYPE::PREFAB) ||
						(type == "Lightsteam.Mesh" && a.at("type") != RESOURCE_TYPE::MESH)) continue;
					items[a.at("id")] = a.value("path", "") + (a.at("type") == RESOURCE_TYPE::MESH ? " / " + a.value("name", "") : "");
				}
			}
			else
			{
				for (auto& node : objects)
				{
					auto id = node.value("UUID", ""), name = node.value("Name", "");
					if (kind == "object") items[id] = name;
					if (kind == "component")
					{
						for (auto& [reference, shapeName] : FindReferences(node, type))
						{
							items[reference] = shapeName.empty() ? name : name + " / " + shapeName + " " + reference.substr(0, 8);
						}
					}
					for (auto& c : node.at("Components"))
					{
						if (kind == "script" && c.at("Type") == SCRIPT)
						{
							for (auto& entry : c.at("Entries"))
							{
								auto cls = entry.value("className", "");
								if (!GetProject().Types().contains(cls)) continue;
								auto& bases = GetProject().Types().at(cls).at("bases");
								if (std::find(bases.begin(), bases.end(), type) != bases.end()) items[entry.at("instanceId")] = name + " / " + cls;
							}
						}
					}
				}
			}
		}
		// The instances on a dropped object that fit a component or script field.
		std::vector<std::string> DroppedReferences(const Json& shape, const Json& node, const std::map<std::string, std::string>& items)
		{
			std::vector<std::string> matches;
			if (shape.value("kind", "") == "component")
			{
				for (auto& [reference, name] : FindReferences(node, shape.value("type", "")))
				{
					matches.push_back(reference);
				}
				return matches;
			}
			for (auto& c : node.at("Components"))
			{
				if (c.at("Type") != SCRIPT) continue;
				for (auto& entry : c.at("Entries"))
				{
					if (items.contains(entry.at("instanceId"))) matches.push_back(entry.at("instanceId"));
				}
			}
			return matches;
		}
		bool FieldControl(const char* label, const Json& shape, Json& value, const Json& objects)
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
						changed |= FieldControl(std::to_string(i).c_str(), shape.at("element"), value[i], objects);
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
						changed |= FieldControl(name.c_str(), part, value.at(name), objects);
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
				std::map<std::string, std::string> items;
				Options(shape, objects, items);
				auto id = value.is_string() ? value.get<std::string>() : "";
				auto preview = id.empty() ? "None" : items.contains(id) ? items.at(id)
																		: "Missing " + id;
				if (ImGui::BeginCombo(label, preview.c_str()))
				{
					if (ImGui::Selectable("None", id.empty()))
					{
						value = nullptr;
						changed = true;
					}
					for (auto& [key, name] : items)
					{
						if (ImGui::Selectable((name + "  " + key.substr(0, 8) + "##" + key).c_str(), id == key))
						{
							value = key;
							changed = true;
						}
					}
					ImGui::EndCombo();
				}
				if (ImGui::BeginDragDropTarget())
				{
					if (kind == "resource")
					{
						if (auto payload = ImGui::AcceptDragDropPayload(shape.at("type") == "Lightsteam.Mesh" ? "MeshCFF" : "ContentBrowserItem"))
						{
							value = static_cast<const char*>(payload->Data);
							changed = true;
						}
					}
					else if (auto payload = ImGui::AcceptDragDropPayload("Nodes"))
					{
						std::string object = static_cast<const char*>(payload->Data);
						if (kind == "script" || kind == "component")
						{
							auto node = std::ranges::find_if(objects, [&](auto& item) { return item.at("UUID") == object; });
							const auto matches = node == objects.end() ? std::vector<std::string>() : DroppedReferences(shape, *node, items);
							if (matches.size() > 1) LOG(LOG_TYPE::ATTENTION, "Multiple matches. Choose an instance in the field picker.");
							if (matches.size() == 1)
							{
								value = matches.front();
								changed = true;
							}
						}
						else
						{
							value = object;
							changed = true;
						}
					}
					ImGui::EndDragDropTarget();
				}
			}
			return changed;
		}
	}
	bool Property(const Json& shape, Json& value, const Json& objects)
	{
		return FieldControl("##Value", shape, value, objects);
	}
}
