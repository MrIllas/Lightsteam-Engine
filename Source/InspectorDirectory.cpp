#include "InspectorComponents.h"
#include "ComponentScript.h"
#include "ModuleEditor.h"
#include "GameObject.h"
#include "WindowCodeEditor.h"
#include "imgui_internal.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

namespace Inspector
{
	const char* ComponentIcon(CO_TYPE type)
	{
		switch (type)
		{
			case TRANSFORM:
				return "Hierarchy.axis-x";
			case MESH_RENDERER:
				return "Hierarchy.cube";
			case RIGIDBODY:
				return "Scene.weight";
			case ANIMATOR:
			case DIRECTOR:
				return "Scene.vector-triangle";
			case PARTICLE_EMITTER:
				return "Hierarchy.sun";
			case CHARACTER_CONTROLLER:
				return "Scene.capsule";
			case REFLECTION_PROBE:
			case LIGHT:
				return "Hierarchy.sun";
			case CAMERA:
				return "Hierarchy.camera";
			case SCRIPT:
				return "Library.CSharp";
			case AUDIO_SOURCE:
			case MUSIC_PLAYER:
			case AUDIO_LISTENER:
				return "Vault.Music";
			case COLLIDERS:
				return "Scene.3d-cube-sphere";
			case JOINTS:
				return "Scene.link";
			default:
				return "Hierarchy.square-dashed";
		}
	}

	namespace
	{
		void ApplyLayer(GameObject& node, int layer, bool children)
		{
			node.layer = layer;
			if (!children)
				return;
			for (GameObject* child : node.children)
				ApplyLayer(*child, layer, true);
		}

		// Draw the text separately so a user-supplied name can't change the ImGui ID.
		bool Tile(const char* id, const std::string& title, const char* icon, float width, bool selected, int count = -1,
			const Section* part = nullptr, bool locked = false)
		{
			const bool warning = part && part->missing;
			const bool disabled = part && !part->data.front().at(part->Entry() ? "enabled" : "Active").get<bool>();
			const bool overridden = part && part->overridden;
			const float font = ImGui::GetFontSize();
			const float height = ImGui::GetFrameHeight() + 4;
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const ImVec2 end{p.x + width, p.y + height};
			bool clicked = ImGui::InvisibleButton(id, {width, height}, ImGuiButtonFlags_EnableNav);
			bool hovered = ImGui::IsItemHovered();
			ImDrawList* list = ImGui::GetWindowDrawList();
			const ImU32 accent = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
			const ImU32 background = ImGui::GetColorU32(hovered ? ImGuiCol_HeaderHovered : ImGuiCol_Button);
			list->AddRectFilled(p, end, background, 4.f);
			if (selected)
			{
				list->AddRectFilled(p, end, ImGui::GetColorU32(ImGuiCol_PlotHistogram, .18f), 4.f);
				list->AddRect(p, end, ImGui::GetColorU32(ImGuiCol_PlotHistogram, .7f), 4.f);
			}
			ImU32 color = selected ? accent : ImGui::GetColorU32(disabled ? ImGuiCol_TextDisabled : ImGuiCol_Text);
			const float top = p.y + (height - font) * .5f;
			float x = p.x + 7;
			float right = end.x - 6;
			if (count >= 0)
			{
				std::string number = std::to_string(count);
				const float length = ImGui::CalcTextSize(number.c_str()).x;
				list->AddText({right - length, top}, ImGui::GetColorU32(ImGuiCol_TextDisabled), number.c_str());
				right -= length + 4;
			}
			const size_t alias = title.rfind(" (");
			const bool compact = alias != std::string::npos && !warning && ImGui::CalcTextSize(title.c_str()).x + font + 5 > right - x;
			if (compact)
			{
				x = p.x + 4;
				right += 2;
			}
			else if (ImTextureID image = ImGui::GetLabelIcon(warning ? "Icon.Warning" : icon))
			{
				ImU32 tint = warning ? IM_COL32(245, 106, 92, 255) : color;
				if (!warning && !disabled && !selected && !strcmp(icon, "Library.CSharp"))
					tint = IM_COL32(184, 164, 234, 255);
				list->AddImage(image, {x, top}, {x + font, top + font}, {0, 0}, {1, 1}, tint);
				x += font + 5;
			}
			if (overridden)
			{
				list->AddCircleFilled({right - 3, top + font * .5f}, 2.5f, IM_COL32(108, 174, 255, 255));
				right -= 10;
			}
			if (locked)
			{
				if (ImTextureID lock = ImGui::GetLabelIcon("Hierarchy.lock"))
					list->AddImage(lock, {right - font, top}, {right, top + font}, {0, 0}, {1, 1}, color);
				right -= font + 4;
			}
			if (right > x)
			{
				const char* text = title.c_str();
				if (alias != std::string::npos && ImGui::CalcTextSize(text).x <= right - x)
				{
					list->AddText({x, top}, color, text, text + alias);
					x += ImGui::CalcTextSize(text, text + alias).x;
					text += alias;
					if (!selected && !disabled)
						color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
				}
				ImGui::PushStyleColor(ImGuiCol_Text, color);
				ImGui::RenderTextEllipsis(list, {x, top}, {right, end.y}, right, text, text + strlen(text), nullptr);
				ImGui::PopStyleColor();
			}
			if (hovered)
			{
				std::string tip = title;
				if (part && count >= 0)
					tip += "\nExecution order: " + std::to_string(count);
				if (warning)
					tip += "\nMissing script";
				if (disabled)
					tip += "\nDisabled";
				if (overridden)
					tip += "\nPrefab override";
				if (locked)
					tip += "\nRead only";
				ImGui::SetItemTooltip("%s", tip.c_str());
			}
			return clicked;
		}
	}

	void Objects::Navigate(const std::string& id)
	{
		Inspector::Navigation& nav = *navigation;
		if (nav.current.empty())
			nav.directoryQuery = panel.filter;
		if (!id.empty())
			nav.recent = id;
		nav.current = id;
		panel.filter = id.empty() ? nav.directoryQuery : "";
		panel.jumpField.clear();
		panel.jumpPending = false;
	}

	void Objects::ObjectBar(const GameConfig& config)
	{
		GameObject* first = nodes.front();
		const float start = ImGui::GetCursorPosX();
		const float width = ImGui::GetContentRegionAvail().x;
		ImGui::BeginDisabled(locked);
		bool active = first->active;
		if (Toggle("##Active", active,
				std::ranges::any_of(nodes, [&](GameObject* o)
		{
			return o->active != active;
		})))
			for (GameObject* o : nodes)
				o->active = active;
		ImGui::SetItemTooltip("Node active");
		ImGui::SameLine();
		const float layerWidth = std::clamp(width * .32f, 68.f, 180.f);
		const float nameWidth = (std::max)(45.f, width - layerWidth - ImGui::GetFrameHeight() - 2 * ImGui::GetStyle().ItemSpacing.x);
		if (nodes.size() == 1)
		{
			ImGui::SetNextItemWidth(nameWidth);
			ImGui::InputText("##Name", &first->name);
			if (ImGui::IsItemDeactivated() && first->name.empty())
				first->name = "NoName";
		}
		else
		{
			ImGui::AlignTextToFramePadding();
			ImGui::Text("%zu nodes selected", nodes.size());
		}
		ImGui::SameLine();
		ImGui::SetCursorPosX(start + width - layerWidth);
		ImGui::SetNextItemWidth(layerWidth);
		const bool mixed = std::ranges::any_of(nodes, [&](GameObject* o)
		{
			return o->layer != first->layer;
		});
		bool layerPrompt = false;
		if (ImGui::BeginCombo("##Layer", mixed ? "-" : config.layers.at(first->layer).c_str()))
		{
			ImGui::SeparatorText("Layer");
			for (int i = 0; i < config.layers.size(); ++i)
			{
				if (config.layers[i].empty() || !ImGui::Selectable(config.layers[i].c_str(), !mixed && i == first->layer))
					continue;
				if (std::ranges::any_of(nodes, [](GameObject* o)
				{
					return !o->children.empty();
				}))
				{
					panel.pendingLayer = i;
					layerPrompt = true;
				}
				else
				{
					for (GameObject* o : nodes)
						o->layer = i;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("Layer");
		ImGui::EndDisabled();

		constexpr const char* layerPromptTitle = "Set layer on children?";
		if (layerPrompt)
			ImGui::OpenPopup(layerPromptTitle);
		if (panel.pendingLayer >= 0)
		{
			if (ImGui::BeginPopupModal(layerPromptTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			{
				const std::string& layer = config.layers.at(panel.pendingLayer);
				if (nodes.size() == 1)
					ImGui::Text("Also set layer \"%s\" on the children of \"%s\"?", layer.c_str(), first->name.c_str());
				else
					ImGui::Text("Also set layer \"%s\" on the children of the %zu selected objects?", layer.c_str(), nodes.size());
				ImGui::Spacing();
				if (ImGui::Button("Only Selected"))
				{
					for (GameObject* o : nodes)
						ApplyLayer(*o, panel.pendingLayer, false);
					panel.pendingLayer = -1;
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine();
				if (ImGui::Button("Include Children"))
				{
					for (GameObject* o : nodes)
						ApplyLayer(*o, panel.pendingLayer, true);
					panel.pendingLayer = -1;
					ImGui::CloseCurrentPopup();
				}
				if (ImGui::IsKeyPressed(ImGuiKey_Escape))
				{
					panel.pendingLayer = -1;
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndPopup();
			}
			else if (!layerPrompt)
			{
				panel.pendingLayer = -1;
			}
		}
	}

	void Objects::PrefabMenu()
	{
		if (playing || nodes.size() != 1 || !nodes.front()->parent)
			return;
		const GameObject* instance = nodes.front();
		while (instance && instance->prefab.is_null())
			instance = instance->parent;
		if (!instance)
			return;

		ImGui::SetNextItemWidth(-FLT_MIN);
		if (!ImGui::BeginCombo("##Prefab", "Prefab", ImGuiComboFlags_HeightLarge))
			return;
		ImGui::BeginDisabled(locked);
		PrefabEditor::Inspector(*nodes.front());
		ImGui::EndDisabled();
		ImGui::EndCombo();
	}

	void Objects::AddButton()
	{
		ImGui::BeginDisabled(locked);
		if (panel.addMenu.Button("Add Component", -FLT_MIN))
			panel.dropScript.clear();
		PasteMenu();
		AttachDrop();
		panel.addMenu.Draw([this]
		{
			return Addable();
		});
		ImGui::EndDisabled();
		EditorProperties::Instance()->newScript.DrawStatus(*nodes.front());
	}

	void Objects::ComponentBar(Section& part)
	{
		const float h = ImGui::GetFrameHeight();
		if (ImGui::ArrowButton("##Back", ImGuiDir_Left))
			Navigate({});
		ImGui::SetItemTooltip("Back to components (Esc)");
		ImGui::SameLine();
		const float reserve = (play ? ImGui::CalcTextSize("Keep").x + h + 15 : 0) + 2 * h + 12;
		ImGui::SetNextItemWidth((std::max)(45.f, ImGui::GetContentRegionAvail().x - reserve));
		if (ImGui::BeginCombo("##Switch", part.title.c_str(), ImGuiComboFlags_HeightLarge))
		{
			for (Inspector::Section& other : sections)
			{
				ImGui::PushID(other.Id(0).c_str());
				if (ImGui::Selectable(other.title.c_str(), &other == &part))
					Navigate(other.Id(0));
				if (&other == &part)
					ImGui::SetItemDefaultFocus();
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		ImGui::SetItemTooltip("%s", part.title.c_str());
		if (play)
		{
			ImGui::SameLine(0, 4);
			Keep(&part);
		}
		ImGui::SameLine(0, 4);
		ImGui::BeginDisabled(locked);
		const char* key = part.Entry() ? "enabled" : "Active";
		bool value = part.data.front().at(key);
		bool mixed = std::ranges::any_of(part.data, [&](const Json& data)
		{
			return data.at(key) != value;
		});
		if (Toggle("##Enabled", value, mixed))
			SetEnabled(part, value);
		ImGui::SetItemTooltip("Enabled");
		ImGui::EndDisabled();
		ImGui::SameLine(0, 4);
		if (ImGui::IconButton("Icon.More", "Component actions"))
			ImGui::OpenPopup("Component actions");
		if (ImGui::BeginPopup("Component actions"))
		{
			Menu(part);
			ImGui::EndPopup();
		}
	}

	void Objects::Header(const GameConfig& config)
	{
		cameraLayers = &config;
		GameObject* first = nodes.front();
		std::string selection = first->uuid;
		for (size_t i = 1; i < nodes.size(); ++i)
			selection += "/" + nodes[i]->uuid;
		navigation = &panel.history[selection];
		Inspector::Navigation& nav = *navigation;
		if (panel.selection != selection)
		{
			panel.selection = selection;
			panel.filter.clear();
			panel.renameId.clear();
			panel.jumpField.clear();
			nav.directoryQuery.clear();
		}
		const bool root = nodes.size() == 1 && !first->parent;
		const bool add = !playing &&
			std::ranges::all_of(nodes, [](GameObject* node)
		{
			return node->parent;
		});
		if (!root)
			BuildDirectory();
		auto current = [&]
		{
			return std::ranges::find_if(sections, [&](Inspector::Section& part)
			{
				return part.Id(0) == nav.current;
			});
		};
		const std::string attached = EditorProperties::Instance()->newScript.TakeAttached();
		if (!attached.empty() &&
			std::ranges::any_of(sections, [&attached](const Section& part)
		{
			return part.Id(0) == attached;
		}))
			Navigate(attached);
		if (!nav.current.empty() && current() == sections.end())
			Navigate({});
		Rename();
		const Inspector::ReferencePick& pick = EditorProperties::Instance()->referencePick;
		if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) &&
			!pick.Active() && !pick.Cancelled())
		{
			if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false))
				panel.focusFilter = true;
			if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsAnyItemActive() && !ImGui::GetCurrentContext()->ActiveIdPreviousFrame)
			{
				if (!panel.filter.empty())
					panel.filter.clear();
				else if (!nav.current.empty())
					Navigate({});
				else
					panel.closeRequested = true;
			}
		}

		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {5, 5});
		const float width = ImGui::GetContentRegionAvail().x;
		ObjectBar(config);
		PrefabMenu();
		if (playing)
		{
			ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_PlotHistogram), "Play");
			ImGui::SameLine();
			Keep();
		}
		if (locked)
			ImGui::TextDisabled("Selection contains locked nodes");
		if (!root)
		{
			std::vector<Inspector::Section>::iterator it = current();
			if (it == sections.end())
			{
				int scripts = int(std::ranges::count(sections, SCRIPT, &Section::type));
				const float columnWidth = (std::max)(1.f, (width - 5) * .5f);
				if (Tile("##All", "Components", "Scene.3d-cube-sphere", columnWidth, !nav.scriptsOnly, int(sections.size())))
					nav.scriptsOnly = false;
				ImGui::SameLine();
				if (Tile("##Scripts", "Scripts", "Library.CSharp", columnWidth, nav.scriptsOnly, scripts))
					nav.scriptsOnly = true;
			}
			else
				ComponentBar(*it);
			if (panel.focusFilter)
			{
				ImGui::SetKeyboardFocusHere();
				panel.focusFilter = false;
			}
			ImGui::SetNextItemWidth(-FLT_MIN);
			ImGui::SearchField("##Find", &panel.filter, ImGuiInputTextFlags_EscapeClearsAll);
			if (ImGui::IsItemEdited())
				panel.scrollPage.clear();
			ImGui::SetItemTooltip("Find (Ctrl+F)");
		}
		if (add)
			AddButton();
		ImGui::PopStyleVar();
	}

	void Objects::Directory()
	{
		Navigation& nav = *navigation;
		const float width = ImGui::GetContentRegionAvail().x;
		const float gap = 5.f;
		const int columns = (std::max)(1, int((width + gap) / (ImGui::GetFontSize() * 9.5f + gap)));
		const float tileWidth = (std::max)(1.f, (width + gap) / columns - gap);
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, 4.f});
		int index = 0;
		int scriptOrder = 0;
		for (Section& part : sections)
		{
			const CO_TYPE type = part.type;
			if (nav.scriptsOnly && type != SCRIPT)
				continue;
			if (index++ % columns)
				ImGui::SameLine();
			const std::string id = part.Id(0);
			ImGui::PushID(id.c_str());
			// Selected nodes can hold the same script at different positions, so number only one node's scripts.
			int order = -1;
			if (type == SCRIPT && nodes.size() == 1)
			{
				++scriptOrder;
				order = scriptOrder;
			}
			if (Tile("##Tile", part.title, ComponentIcon(type), tileWidth, nav.recent == id, order, &part, locked))
				Navigate(id);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
				ImGui::OpenPopup("Component actions");
			if (type == SCRIPT && !playing && !locked && nodes.size() == 1)
			{
				if (ImGui::BeginDragDropSource())
				{
					ImGui::SetDragDropPayload("InspectorScript", id.c_str(), id.size() + 1);
					ImGui::TextUnformatted(part.title.c_str());
					ImGui::EndDragDropSource();
				}
				if (ImGui::BeginDragDropTarget())
				{
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("InspectorScript"))
						pending = [this, id, from = std::string(static_cast<const char*>(payload->Data))]
						{
							std::vector<ScriptEntry>& list = nodes.front()->GetComponent<ComponentScript>(SCRIPT)->entries;
							std::vector<ScriptEntry>::iterator src = std::ranges::find(list, from, &ScriptEntry::instanceId);
							std::vector<ScriptEntry>::iterator dst = std::ranges::find(list, id, &ScriptEntry::instanceId);
							if (src == list.end() || dst == list.end())
								return;
							if (src < dst)
								std::rotate(src, src + 1, dst + 1);
							if (dst < src)
								std::rotate(dst, src, src + 1);
						};
					ImGui::EndDragDropTarget();
				}
			}
			if (ImGui::BeginPopup("Component actions"))
			{
				Menu(part);
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}
		if (index > 0)
			drewSection = true;
		if (nav.scriptsOnly && !drewSection)
		{
			ImGui::TextDisabled("No attached scripts");
			drewSection = true;
		}
		ImGui::PopStyleVar();
	}

	void Objects::Body()
	{
		if (nodes.size() == 1 && !nodes.front()->parent)
		{
			if (ImGui::Button("Open Lighting"))
				EditorProperties::Instance()->openLighting();
			if (ImGui::Button("Open Post-Processing"))
				EditorProperties::Instance()->openPostProcessing();
			return;
		}
		Inspector::Navigation& nav = *navigation;
		const std::string page = nav.current.empty() ? (nav.scriptsOnly ? "scripts" : "components") : nav.current;
		const std::string scrollKey = panel.filter.empty() ? page : page + "/search";
		const std::string scrollPage = panel.selection + "/" + scrollKey;
		if (panel.scrollPage != scrollPage)
		{
			ImGui::SetScrollY(panel.scrollPage.empty() ? 0.f : nav.scroll[scrollKey]);
			panel.scrollPage = scrollPage;
		}
		else
			nav.scroll[scrollKey] = ImGui::GetScrollY();

		panel.inResults = nav.current.empty() && !panel.filter.empty();
		if (panel.inResults)
			Results();
		else if (nav.current.empty())
		{
			if (ambiguous)
				ImGui::TextWrapped("Give repeated components unique names to edit them together.");
			Directory();
		}
		else
		{
			for (Inspector::Section& part : sections)
			{
				if (part.Id(0) != nav.current)
					continue;
				const float start = ImGui::GetCursorPosY();
				Details(part, panel.filter.empty());
				drewSection = panel.filter.empty() || ImGui::GetCursorPosY() > start;
				break;
			}
		}
	}
} // namespace Inspector
