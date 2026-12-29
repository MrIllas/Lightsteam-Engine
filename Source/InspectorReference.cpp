#include <cfloat>
#include "InspectorReference.h"
#include "Authoring.h"
#include "GameObject.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "WindowLibrary.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <optional>

namespace Inspector
{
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
				auto add = [&](const std::string& key, const std::string& component)
				{
					const int index = ++counts[component];
					auto title = name + " / " + Label(component) + " " + std::to_string(index);
					items.push_back({key, title, path, id});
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
		auto* root = SceneProperties::Instance()->root;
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
		if (mixed) preview = "-";
		else if (id.empty()) preview = "None";
		else if (kind == "object")
		{
			if (auto* node = Scripts::Find(root, id)) preview = node->name;
		}
		else
		{
			auto match = std::ranges::find(choices(), id, &Choice::id);
			if (match != choices().end()) preview = match->name;
		}
		bool changed = false;
		ImGui::PushID(label);
		SizePopup();
		if (ImGui::BeginCombo(label, preview.c_str()))
		{
			changed = Search(search, id, choices());
			ImGui::EndCombo();
		}
		if (ImGui::BeginDragDropTarget())
		{
			if (auto* payload = ImGui::AcceptDragDropPayload("Nodes"))
			{
				const std::string node = static_cast<const char*>(payload->Data);
				if (kind == "object" && Scripts::Find(root, node))
				{
					id = node;
					changed = true;
				}
				else
				{
					const auto& options = choices();
					auto count = std::ranges::count(options, node, &Choice::node);
					if (count == 1)
					{
						id = std::ranges::find(options, node, &Choice::node)->id;
						changed = true;
					}
					else if (count > 1)
					{
						droppedNode = node;
						ImGui::OpenPopup("Choose instance");
					}
				}
			}
			ImGui::EndDragDropTarget();
		}
		if (ImGui::BeginPopup("Choose instance"))
		{
			ImGui::TextDisabled("Choose an instance");
			for (const auto& item : choices())
			{
				if (item.node != droppedNode) continue;
				if (ImGui::Selectable(item.name.c_str(), id == item.id))
				{
					id = item.id;
					changed = true;
				}
			}
			ImGui::EndPopup();
		}
		ImGui::PopID();
		return changed;
	}
}
