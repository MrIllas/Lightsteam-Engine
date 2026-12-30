#include "InspectorReference.h"
#include "InspectorComponents.h"
#include "Authoring.h"
#include "GameObject.h"
#include "ModuleEditor.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <optional>

namespace Inspector
{
	bool ReferencePick::Active() const
	{
		const int frame = ImGui::GetFrameCount();
		return field && (seen == frame || seen == frame - 1) && revision == SceneProperties::Instance()->selectionRevision &&
			   generation == ScriptUI::Scene().generation;
	}

	bool ReferencePick::Cancelled() const
	{
		return cancelled == ImGui::GetFrameCount();
	}

	void ReferencePick::Cancel()
	{
		*this = {};
		cancelled = ImGui::GetFrameCount();
	}

	bool ReferencePick::Compatible(const GameObject& node) const
	{
		return compatible.contains(node.uuid);
	}

	void ReferencePick::Choose(GameObject* node)
	{
		if (Active() && node && Compatible(*node)) candidate = node->uuid;
	}

	bool ReferencePick::Multiple() const
	{
		return Active() && batch;
	}

	void ReferencePick::Finish()
	{
		if (Multiple()) finish = true;
	}

	std::string ReferencePick::Highlight() const
	{
		const int frame = ImGui::GetFrameCount();
		if (highlighted != frame && highlighted != frame - 1) return {};
		return highlight;
	}

	void ReferencePick::Point(GameObject* node, bool hovered)
	{
		if (!Active()) return;
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))
		{
			Cancel();
			return;
		}
		if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || ImGui::GetDragDropPayload()) return;
		if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) && !ImGui::GetIO().WantTextInput) Finish();
		if (!hovered) return;
		const bool valid = node && Compatible(*node);
		if (valid)
		{
			highlight = node->uuid;
			highlighted = ImGui::GetFrameCount();
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) Choose(node);
		}
		if (node && !valid) ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
		const char* name = valid ? node->name.c_str() : node ? "Incompatible target" : "Pick in Scene";
		if (batch)
		{
			ImGui::SetTooltip("%s   %zu picked\nClick to add   Enter to finish   Esc to cancel", name, choices.size());
		}
		else
		{
			ImGui::SetTooltip("%s\nClick to assign   Esc to cancel", name);
		}
	}

	namespace
	{
		struct Choice
		{
			std::string id, name, path, node;
		};

		bool Compatible(Resource* resource, RESOURCE_TYPE type)
		{
			if (!resource) return false;
			const auto actual = resource->GetType();
			if (actual == RESOURCE_TYPE::SCRIPT || IsEditorDocument(actual)) return false;
			const auto& path = resource->GetAssetsFile();
			auto* files = FileSystemProperties::Instance();
			if (files->IsProjectPath(path) && !files->CanUserRead(path)) return false;
			if (type == RESOURCE_TYPE::TEXTURE && actual == RESOURCE_TYPE::RENDER_TEXTURE) return true;
			return type == RESOURCE_TYPE::UNKNOWN || actual == type;
		}

		Choice AssetChoice(Resource& resource)
		{
			Choice item{resource.GetUUID(), resource.GetName(), resource.GetAssetsFile()};
			if (auto* mesh = dynamic_cast<ResourceMesh*>(&resource))
			{
				auto* model = ResourceProperties::Instance()->Find<ResourceModel>(mesh->modelUuid.c_str());
				if (model)
				{
					item.path = model->GetAssetsFile();
					if (item.name.empty()) item.name = model->GetName();
					if (model->meshes.size() > 1)
					{
						auto index = std::ranges::find(model->meshes, mesh) - model->meshes.begin();
						item.name += " / Mesh " + std::to_string(index + 1);
					}
				}
			}
			if (item.name.empty()) item.name = item.path.empty() ? item.id : item.path;
			return item;
		}

		std::vector<Choice> SceneChoices(const Json& objects, const std::string& kind, const std::string& type)
		{
			std::vector<Choice> items;
			std::map<std::string, std::string> paths;
			for (const auto& node : objects)
			{
				const auto id = node.at("UUID").get<std::string>();
				const auto name = node.value("Name", "");
				const auto parent = paths.find(node.value("Parent_UUID", ""));
				const auto path = parent == paths.end() ? name : parent->second + "/" + name;
				paths.emplace(id, path);
				if (kind == "object")
				{
					items.push_back({id, name, path, id});
					continue;
				}

				// Number repeated components in Inspector order, never in UUID order.
				std::map<std::string, int> counts;
				GameObject* owner = nullptr;
				auto add = [&](const std::string& key, const std::string& component)
				{
					auto title = kind == "script" ? component : Label(component);
					if (!owner && node.contains("Editor") && node.at("Editor").contains("componentNames"))
						owner = Scripts::Find(SceneProperties::Instance()->root, id);
					const auto alias = owner ? InstanceName(*owner, key) : std::string{};
					if (!alias.empty())
					{
						title = alias + " (" + (kind == "script" ? "C# " : "") + title + ")";
					}
					else if (int ordinal = ++counts[component]; ordinal > 1)
					{
						title += " " + std::to_string(ordinal);
					}
					items.push_back({key, name + " / " + title, path, id});
				};
				if (kind == "component")
				{
					auto matches = Authoring::FindReferences(node, type);
					if (matches.contains(id)) items.push_back({id, name, path, id});
					for (const auto& component : node.at("Components"))
					{
						auto key = component.value("UUID", "");
						if (matches.contains(key)) add(key, matches.at(key));
						if (!component.contains("Entries")) continue;
						for (const auto& entry : component.at("Entries"))
						{
							key = entry.value("instanceId", "");
							if (matches.contains(key)) add(key, matches.at(key));
						}
					}
				}
				else if (kind == "script")
				{
					const auto& types = Authoring::GetProject().Types();
					for (const auto& component : node.at("Components"))
					{
						if (component.at("Type") != SCRIPT) continue;
						for (const auto& entry : component.at("Entries"))
						{
							auto cls = entry.value("className", "");
							if (!types.contains(cls)) continue;
							const auto& bases = types.at(cls).at("bases");
							if (std::find(bases.begin(), bases.end(), type) != bases.end()) add(entry.at("instanceId"), cls);
						}
					}
				}
			}
			return items;
		}

		void SizePopup()
		{
			const auto preferred = (std::max)(ImGui::GetFontSize() * 26, ImGui::CalcItemWidth());
			const auto width = (std::min)(preferred, ImGui::GetMainViewport()->WorkSize.x * .9f);
			ImGui::SetNextWindowSizeConstraints({width, 0}, {width, FLT_MAX});
		}

		bool Reveal(WindowLibrary& library, const std::string& path)
		{
			auto icon = ImGui::GetLabelIcon("Hierarchy.search");
			const auto size = ImGui::GetFontSize();
			bool clicked = icon ? ImGui::ImageButton("##Reveal", icon, {size, size}) : ImGui::Button(">");
			ImGui::SetItemTooltip("Show in Library\n%s", path.c_str());
			if (clicked && !library.RevealFile(path))
			{
				LOG(LOG_TYPE::ATTENTION, "Cannot find %s in the Library.", path.c_str());
			}
			return clicked;
		}

		bool PickButton(bool picking, bool batch)
		{
			const float size = ImGui::GetFrameHeight();
			if (picking) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
			const bool pressed = ImGui::Button("##Pick", {size, size});
			if (picking) ImGui::PopStyleColor();
			auto* draw = ImGui::GetWindowDrawList();
			const auto color = ImGui::GetColorU32(ImGuiCol_Text);
			const auto min = ImGui::GetItemRectMin();
			const float step = size / 20.f;
			auto point = [&](float x, float y) { return ImVec2(min.x + step * x, min.y + step * y); };
			draw->AddLine(point(14, 6), point(11, 9), color, 3.8f * step);
			draw->AddLine(point(8, 6), point(14, 12), color, 1.6f * step);
			draw->AddLine(point(9, 7), point(4, 12), color, 1.3f * step);
			draw->AddLine(point(13, 11), point(8, 16), color, 1.3f * step);
			draw->AddLine(point(4, 12), point(4, 16), color, 1.3f * step);
			draw->AddLine(point(4, 16), point(8, 16), color, 1.3f * step);
			ImGui::SetItemTooltip("%s", picking ? "Cancel picking" : batch ? "Pick multiple nodes in Scene or Find" : "Pick in Scene or Find");
			return pressed;
		}

		bool Search(std::string& search, std::string& id, const std::vector<Choice>& items, WindowLibrary* library = nullptr)
		{
			const bool opening = ImGui::IsWindowAppearing();
			if (opening)
			{
				search.clear();
				ImGui::SetKeyboardFocusHere();
			}
			ImGui::SetNextItemWidth(-FLT_MIN);
			bool enter = ImGui::InputTextWithHint("##Find", "Search by name or path...", &search, ImGuiInputTextFlags_EnterReturnsTrue);
			const bool reset = opening || ImGui::IsItemEdited();
			bool changed = false;
			bool revealed = false;
			if (ImGui::BeginChild("Results", {0, ImGui::GetTextLineHeightWithSpacing() * 11}))
			{
				if (reset) ImGui::SetScrollY(0);
				if (search.empty() && ImGui::Selectable("None", id.empty()))
				{
					id.clear();
					changed = true;
				}
				bool found = false;
				for (const auto& item : items)
				{
					if (!Match(item.name, search) && !Match(item.path, search)) continue;
					ImGui::PushID(item.id.c_str());
					const bool show = library && !item.path.empty();
					const float size = ImGui::GetFontSize() + 2 * ImGui::GetStyle().FramePadding.x;
					float width = ImGui::GetContentRegionAvail().x;
					if (show) width -= size + ImGui::GetStyle().ItemSpacing.x;
					auto text = item.name + "\n" + item.path;
					if (ImGui::Selectable(text.c_str(), id == item.id, 0, {width, 0}) || (enter && !found))
					{
						id = item.id;
						changed = true;
					}
					ImGui::SetItemTooltip("%s", text.c_str());
					if (show)
					{
						ImGui::SameLine();
						if (Reveal(*library, item.path)) revealed = true;
					}
					ImGui::PopID();
					found = true;
				}
				if (!found) ImGui::TextDisabled("No matches");
			}
			ImGui::EndChild();
			if (changed || revealed) ImGui::CloseCurrentPopup();
			return changed;
		}
	}

	bool ReferencePicker::Asset(const char* label, std::string& id, RESOURCE_TYPE type, bool mixed)
	{
		auto* resources = ResourceProperties::Instance();
		auto* asset = resources->Find<Resource>(id.c_str());
		Choice current;
		if (!mixed && Compatible(asset, type)) current = AssetChoice(*asset);
		std::string preview = current.name;
		if (mixed) preview = "-";
		else if (id.empty()) preview = "None";
		else if (preview.empty()) preview = "Missing asset";
		const bool show = library && !current.path.empty();
		bool changed = false;
		ImGui::PushID(label);
		ImGui::BeginGroup();
		if (show)
		{
			const float size = ImGui::GetFontSize() + 2 * ImGui::GetStyle().FramePadding.x;
			ImGui::SetNextItemWidth((std::max)(16.f, ImGui::CalcItemWidth() - size - ImGui::GetStyle().ItemSpacing.x));
		}
		SizePopup();
		if (ImGui::BeginCombo(label, preview.c_str()))
		{
			std::vector<Choice> items;
			for (auto& [key, resource] : resources->resources)
			{
				if (Compatible(resource, type)) items.push_back(AssetChoice(*resource));
			}
			std::ranges::sort(items, {}, &Choice::path);
			changed = Search(search, id, items, library);
			ImGui::EndCombo();
		}
		if (!current.path.empty()) ImGui::SetItemTooltip("%s", current.path.c_str());
		if (ImGui::BeginDragDropTarget())
		{
			auto payload = type == RESOURCE_TYPE::MESH ? "MeshCFF" : "ContentBrowserItem";
			if (auto* dropped = ImGui::AcceptDragDropPayload(payload))
			{
				auto* key = static_cast<const char*>(dropped->Data);
				if (Compatible(resources->Find<Resource>(key), type))
				{
					id = key;
					changed = true;
				}
			}
			ImGui::EndDragDropTarget();
		}
		if (show)
		{
			ImGui::SameLine();
			Reveal(*library, current.path);
		}
		ImGui::EndGroup();
		ImGui::PopID();
		return changed;
	}

	bool ReferencePicker::Scene(const char* label, std::string& id, const Json& objects, const std::string& kind, const std::string& type, bool mixed)
	{
		return SceneField(label, id, objects, kind, type, mixed, nullptr);
	}

	bool ReferencePicker::Collection(Json& value, const Json& objects, const Json& element)
	{
		const auto kind = element.value("kind", "");
		const auto type = element.value("type", "");
		if (kind == "object" || kind == "component" || kind == "script")
		{
			std::string id;
			return SceneField("##Collection", id, objects, kind, type, false, &value);
		}
		if (kind != "resource" || (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) ||
			!ImGui::BeginDragDropTarget()) return false;
		const auto resource = Authoring::ResourceType(type);
		bool changed = false;
		if (const auto* payload = ImGui::AcceptDragDropPayload(resource == RESOURCE_TYPE::MESH ? "MeshCFF" : "ContentBrowserItem"))
		{
			const auto* key = static_cast<const char*>(payload->Data);
			if (Compatible(ResourceProperties::Instance()->Find<Resource>(key), resource))
			{
				value.push_back(key);
				changed = true;
			}
		}
		ImGui::EndDragDropTarget();
		return changed;
	}

	bool ReferencePicker::SceneField(const char* label, std::string& id, const Json& objects, const std::string& kind,
									 const std::string& type, bool mixed, Json* collection)
	{
		auto* root = SceneProperties::Instance()->root;
		auto& picking = EditorProperties::Instance()->referencePick;
		std::optional<std::vector<Choice>> items;
		auto choices = [&]() -> const std::vector<Choice>&
		{
			if (!items)
			{
				if (objects.is_null()) items = SceneChoices(Scripts::Snapshot(root), kind, type);
				else items = SceneChoices(objects, kind, type);
			}
			return *items;
		};
		std::string preview = "Missing reference";
		GameObject* target = nullptr;
		if (mixed) preview = "-";
		else if (id.empty()) preview = "None";
		else if (kind == "object")
		{
			target = Scripts::Find(root, id);
			if (target) preview = target->name;
		}
		else
		{
			auto match = std::ranges::find(choices(), id, &Choice::id);
			if (match != choices().end())
			{
				preview = match->name;
				target = Scripts::Find(root, match->node);
			}
		}
		bool changed = false;
		ImGui::PushID(label);
		const ImGuiID field = ImGui::GetID("##Pick");
		const bool disabled = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
		if (picking.field == field && (disabled || !picking.Active())) picking.Cancel();
		const bool active = picking.field == field;
		if (active) picking.seen = ImGui::GetFrameCount();
		const float size = ImGui::GetFrameHeight();
		if (!collection)
		{
			ImGui::BeginGroup();
			const float reserve = (size + 2) * (target ? 2 : 1);
			const float width = (std::max)(16.f, ImGui::CalcItemWidth() - reserve);
			ImGui::SetNextItemWidth(width);
			SizePopup();
			if (ImGui::BeginCombo("##Reference", preview.c_str(), width < 72.f ? ImGuiComboFlags_NoArrowButton : 0))
			{
				changed = Search(search, id, choices());
				ImGui::EndCombo();
			}
			if (target && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			{
				picking.highlight = target->uuid;
				picking.highlighted = ImGui::GetFrameCount();
				ImGui::SetTooltip("%s", preview.c_str());
			}
		}
		std::string node;
		if (active) node.swap(picking.candidate);
		if (!disabled && ImGui::BeginDragDropTarget())
		{
			if (auto* payload = ImGui::AcceptDragDropPayload("Nodes"))
			{
				node = static_cast<const char*>(payload->Data);
			}
			ImGui::EndDragDropTarget();
		}
		if (target)
		{
			ImGui::SameLine(0, 2);
			const auto icon = ImGui::GetLabelIcon("Scene.focus-centered");
			const float glyph = ImGui::GetFontSize();
			ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, ImGui::GetStyle().FramePadding.y);
			bool clicked = icon ? ImGui::ImageButton("##Locate", icon, {glyph, glyph}) : ImGui::Button("F", {size, size});
			ImGui::PopStyleVar();
			if (clicked) picking.locate = target->uuid;
			ImGui::SetItemTooltip("Frame %s in the Scene", target->name.c_str());
		}
		ImGui::SameLine(0, 2);
		if (PickButton(active, collection != nullptr))
		{
			picking.Cancel();
			if (!active)
			{
				picking.field = field;
				picking.revision = SceneProperties::Instance()->selectionRevision;
				picking.generation = ScriptUI::Scene().generation;
				picking.batch = collection != nullptr;
				picking.seen = ImGui::GetFrameCount();
				for (const auto& option : choices()) picking.compatible.insert(option.node);
			}
		}
		if (!collection)
		{
			if (label[0] != '#')
			{
				ImGui::SameLine();
				ImGui::TextUnformatted(label);
			}
			ImGui::EndGroup();
		}
		auto select = [&](const std::string& choice)
		{
			if (active && picking.batch)
			{
				picking.choices.push_back(choice);
				return;
			}
			if (collection) collection->push_back(choice);
			else id = choice;
			changed = true;
		};
		if (!node.empty())
		{
			const auto& options = choices();
			const auto count = std::ranges::count(options, node, &Choice::node);
			if (count == 1)
			{
				select(std::ranges::find(options, node, &Choice::node)->id);
			}
			else if (count > 1)
			{
				droppedNode = node;
				ImGui::OpenPopup("Choose instance");
			}
		}
		if (ImGui::BeginPopup("Choose instance"))
		{
			ImGui::TextDisabled("Choose an instance");
			for (const auto& item : choices())
			{
				if (item.node != droppedNode) continue;
				ImGui::PushID(item.id.c_str());
				if (ImGui::Selectable(item.name.c_str(), id == item.id)) select(item.id);
				ImGui::PopID();
			}
			ImGui::EndPopup();
		}
		if (active && collection && picking.finish)
		{
			const auto& options = choices();
			if (!picking.choices.empty() && std::ranges::all_of(picking.choices, [&](const auto& choice)
				{ return std::ranges::find(options, choice, &Choice::id) != options.end(); }))
			{
				for (const auto& choice : picking.choices) collection->push_back(choice);
				changed = true;
			}
			picking.Cancel();
		}
		if (active && changed) picking.Cancel();
		ImGui::PopID();
		return changed;
	}
}
