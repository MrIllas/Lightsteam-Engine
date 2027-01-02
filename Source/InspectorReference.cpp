#define IMGUI_DEFINE_MATH_OPERATORS
#include "InspectorReference.h"
#include "InspectorComponents.h"
#include "Authoring.h"
#include "CameraAsset.h"
#include "GameObject.h"
#include "ModuleEditor.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "ImGui/imgui_internal.h"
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
		if (Active() && node && Compatible(*node))
			candidate = node->uuid;
	}

	bool ReferencePick::Multiple() const
	{
		return Active() && batch;
	}

	void ReferencePick::Finish()
	{
		if (Multiple())
			finish = true;
	}

	std::string ReferencePick::Highlight() const
	{
		const int frame = ImGui::GetFrameCount();
		if (highlighted != frame && highlighted != frame - 1)
			return {};
		return highlight;
	}

	void ReferencePick::Show(const std::string& node)
	{
		highlight = node;
		highlighted = ImGui::GetFrameCount();
	}

	void ReferencePick::Point(GameObject* node, bool hovered)
	{
		if (!Active())
			return;
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))
		{
			Cancel();
			return;
		}
		if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || ImGui::GetDragDropPayload())
			return;
		if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) && !ImGui::GetIO().WantTextInput)
			Finish();
		if (!hovered)
			return;
		const bool valid = node && Compatible(*node);
		if (valid)
		{
			Show(node->uuid);
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
				Choose(node);
		}
		if (node && !valid)
			ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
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
		bool Compatible(Resource* resource, RESOURCE_TYPE type)
		{
			if (!resource)
				return false;
			const RESOURCE_TYPE actual = resource->GetType();
			if (actual == RESOURCE_TYPE::SCRIPT || IsEditorDocument(actual))
				return false;
			const std::string& path = resource->GetAssetsFile();
			const FileSystemProperties* files = FileSystemProperties::Instance();
			if (files->IsProjectPath(path) && !files->CanUserRead(path))
				return false;
			if (type == RESOURCE_TYPE::TEXTURE && actual == RESOURCE_TYPE::RENDER_TEXTURE)
				return true;
			return type == RESOURCE_TYPE::UNKNOWN || actual == type;
		}

		PickerItem AssetItem(Resource& resource)
		{
			PickerItem item{resource.GetUUID(), resource.GetName(), resource.GetAssetsFile()};
			if (ResourceMesh* mesh = dynamic_cast<ResourceMesh*>(&resource))
			{
				ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(mesh->modelUuid.c_str());
				if (model)
				{
					item.path = model->GetAssetsFile();
					if (item.name.empty())
						item.name = model->GetName();
					if (item.name.empty())
						item.name = ProjectManager::GetFilename(item.path);
					if (model->meshes.size() > 1)
					{
						const std::ptrdiff_t index = std::ranges::find(model->meshes, mesh) - model->meshes.begin();
						item.name += " / Mesh " + std::to_string(index + 1);
					}
				}
			}
			if (item.name.empty())
				item.name = item.path.empty() ? item.id : ProjectManager::GetFilename(item.path);
			return item;
		}

		std::vector<PickerItem> SceneItems(const Json& objects, const std::string& kind, const std::string& type)
		{
			std::vector<PickerItem> items;
			std::map<std::string, std::string> paths;
			for (const Json& node : objects)
			{
				const std::string id = node.at("UUID").get<std::string>();
				const std::string name = node.value("Name", "");
				const std::map<std::string, std::string>::const_iterator parent = paths.find(node.value("Parent_UUID", ""));
				const std::string path = parent == paths.end() ? name : parent->second + "/" + name;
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
					std::string title = kind == "script" ? component : Label(component);
					if (!owner && node.contains("Editor") && node.at("Editor").contains("componentNames"))
						owner = Scripts::Find(SceneProperties::Instance()->root, id);
					const std::string alias = owner ? InstanceName(*owner, key) : std::string{};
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
					const std::map<std::string, std::string> matches = Authoring::FindReferences(node, type);
					if (matches.contains(id))
						items.push_back({id, name, path, id});
					for (const Json& component : node.at("Components"))
					{
						std::string key = component.value("UUID", "");
						if (matches.contains(key))
							add(key, matches.at(key));
						if (!component.contains("Entries"))
							continue;
						for (const Json& entry : component.at("Entries"))
						{
							key = entry.value("instanceId", "");
							if (matches.contains(key))
								add(key, matches.at(key));
						}
					}
				}
				else if (kind == "script")
				{
					const Json& types = Authoring::GetProject().Types();
					for (const Json& component : node.at("Components"))
					{
						if (component.at("Type") != SCRIPT)
							continue;
						for (const Json& entry : component.at("Entries"))
						{
							const std::string cls = entry.value("className", "");
							if (!types.contains(cls))
								continue;
							const Json& bases = types.at(cls).at("bases");
							if (std::find(bases.begin(), bases.end(), type) != bases.end())
								add(entry.at("instanceId"), cls);
						}
					}
				}
			}
			return items;
		}

		bool PickButton(bool picking, bool batch)
		{
			const float size = ImGui::GetFrameHeight();
			if (picking)
				ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
			const bool pressed = ImGui::Button("##Pick", {size, size});
			if (picking)
				ImGui::PopStyleColor();
			ImDrawList* draw = ImGui::GetWindowDrawList();
			const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
			const ImVec2 min = ImGui::GetItemRectMin();
			const float step = size / 20.f;
			auto point = [&](float x, float y)
			{
				return ImVec2(min.x + step * x, min.y + step * y);
			};
			draw->AddLine(point(14, 6), point(11, 9), color, 3.8f * step);
			draw->AddLine(point(8, 6), point(14, 12), color, 1.6f * step);
			draw->AddLine(point(9, 7), point(4, 12), color, 1.3f * step);
			draw->AddLine(point(13, 11), point(8, 16), color, 1.3f * step);
			draw->AddLine(point(4, 12), point(4, 16), color, 1.3f * step);
			draw->AddLine(point(4, 16), point(8, 16), color, 1.3f * step);
			ImGui::SetItemTooltip("%s", picking ? "Cancel picking" : batch ? "Pick multiple nodes in Scene or Find" : "Pick in Scene or Find");
			return pressed;
		}

		enum class Press
		{
			None,
			Name,
			NameTwice,
			Picker
		};

		// Draws the name of the value and the button that opens the picker.
		Press DrawField(const std::string& name, bool open, float reserved, Resource* texture = nullptr, ImU32 swatch = 0)
		{
			const float size = ImGui::GetFrameHeight();
			const float width = std::max(16.f, ImGui::CalcItemWidth() - size - 2 - reserved);
			const ImGuiStyle& style = ImGui::GetStyle();
			LibraryThumbnails* thumbnails = ObjectPicker::Instance().thumbnails;
			const bool preview = swatch || (texture && thumbnails);
			const float side = preview ? std::min(size * 2, width * .4f) : 0.f;
			const float height = std::max(size, side + 4.f);
			Press press = Press::None;
			ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[open ? ImGuiCol_FrameBgActive : ImGuiCol_FrameBg]);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, style.Colors[ImGuiCol_FrameBgHovered]);
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, style.Colors[ImGuiCol_FrameBgActive]);
			if (ImGui::Button("##Reference", {width, height}))
				press = Press::Name;
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				press = Press::NameTwice;
			const ImGuiLastItemData item = ImGui::GetCurrentContext()->LastItemData;
			const ImVec2 min = item.Rect.Min;
			const ImVec2 max = item.Rect.Max;
			ImDrawList* draw = ImGui::GetWindowDrawList();
			float textX = min.x + style.FramePadding.x;
			if (preview && ImGui::IsItemVisible())
			{
				const ImVec2 start(min.x + 2, min.y + (height - side) * .5f);
				const ImVec2 end = start + ImVec2(side, side);
				if (swatch)
				{
					draw->AddRectFilled(start, end, ImGui::GetColorU32(swatch), 3);
				}
				else
				{
					ImGui::RenderColorRectWithAlphaCheckerboard(draw, start, end, 0, style.Alpha, side / 8, {0, 0}, 3);
					const LibraryTile::Asset tile{LibraryTile::Type::Texture, texture->GetAssetsFile(), texture};
					LibraryTile::Draw(*thumbnails, tile, start, side, true, false);
				}
				textX = end.x + style.ItemInnerSpacing.x;
			}
			ImGui::RenderTextEllipsis(draw, {textX, min.y + (height - ImGui::GetFontSize()) * .5f},
				{max.x - 2, max.y}, max.x - 2, name.c_str(), nullptr, nullptr);
			ImGui::SameLine(0, 2);
			if (ImGui::Button("##Picker", {size, height}))
				press = Press::Picker;
			ImGui::PopStyleColor(3);
			const ImVec2 center = (ImGui::GetItemRectMin() + ImGui::GetItemRectMax()) * .5f;
			const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
			ImGui::GetWindowDrawList()->AddCircle(center, size * .25f, color, 0, std::max(1.f, size * .06f));
			ImGui::GetWindowDrawList()->AddCircleFilled(center, size * .09f, color);
			ImGui::SetItemTooltip(open ? "Accept and close the picker" : "Choose from a list");
			// Tooltips and drops go to the name.
			ImGui::GetCurrentContext()->LastItemData = item;
			return press;
		}

		void DrawLabel(const char* label)
		{
			const char* end = ImGui::FindRenderedTextEnd(label);
			if (end == label)
				return;
			ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
			ImGui::TextUnformatted(label, end);
		}

		std::vector<PickerItem> Sorted(std::vector<PickerItem> items, const FieldOptions& options)
		{
			std::ranges::stable_sort(items, [](const PickerItem& a, const PickerItem& b)
			{
				const int order = _stricmp(a.name.c_str(), b.name.c_str());
				if (order != 0)
					return order < 0;
				return _stricmp(a.path.c_str(), b.path.c_str()) < 0;
			});
			items.insert(items.begin(), options.builtin.begin(), options.builtin.end());
			if (options.optional)
				items.insert(items.begin(), {.name = options.empty, .special = true});
			return items;
		}

		bool Accepts(Resource* resource, RESOURCE_TYPE type, const FieldOptions& options)
		{
			return Compatible(resource, type) && (!options.filter || options.filter(*resource));
		}

		PickerRequest AssetRequest(RESOURCE_TYPE type, const FieldOptions& options)
		{
			PickerRequest request;
			request.title = options.title.empty() ? std::string("Select ") + LibraryTile::TypeName(type) : options.title;
			request.type = type;
			request.anyType = type == RESOURCE_TYPE::UNKNOWN;
			request.deferred = options.deferred;
			request.refresh = [type, options]
			{
				std::vector<PickerItem> items;
				if (options.items)
					return Sorted(options.items(), options);
				for (const std::pair<const std::string, Resource*>& entry : ResourceProperties::Instance()->resources)
				{
					if (Accepts(entry.second, type, options))
						items.push_back(AssetItem(*entry.second));
				}
				return Sorted(std::move(items), options);
			};
			request.items = request.refresh();
			return request;
		}

		PickerRequest MeshRequest(const ResourceModel& model, const FieldOptions& options)
		{
			PickerRequest request;
			request.title = "Select Mesh in " + ProjectManager::GetFilename(model.GetAssetsFile());
			request.type = RESOURCE_TYPE::MESH;
			request.deferred = options.deferred;
			const std::string id = model.GetUUID();
			request.refresh = [id]
			{
				std::vector<PickerItem> items;
				const ResourceModel* source = ResourceProperties::Instance()->Find<ResourceModel>(id.c_str());
				if (!source)
					return items;
				for (ResourceMesh* mesh : source->meshes)
				{
					if (mesh)
						items.push_back(AssetItem(*mesh));
				}
				return items;
			};
			request.items = request.refresh();
			return request;
		}

		// Returns whether a dropped asset changed the value.
		bool DropAsset(ImGuiID field, std::string& id, RESOURCE_TYPE type, const FieldOptions& options)
		{
			if (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled)
				return false;
			const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
			if (!dragged || (!dragged->IsDataType("ContentBrowserItem") && !dragged->IsDataType("MeshCFF")))
				return false;
			Resource* resource = ResourceProperties::Instance()->Find<Resource>(static_cast<const char*>(dragged->Data));
			ResourceModel* model = type == RESOURCE_TYPE::MESH ? dynamic_cast<ResourceModel*>(resource) : nullptr;
			if (model && model->meshes.empty())
				return false;
			if (!model && !Accepts(resource, type, options))
				return false;
			if (!ImGui::BeginDragDropTarget())
				return false;
			const bool dropped = ImGui::AcceptDragDropPayload(dragged->DataType) != nullptr;
			ImGui::EndDragDropTarget();
			if (!dropped)
				return false;
			if (model && model->meshes.size() > 1)
			{
				ObjectPicker::Instance().Open(field, MeshRequest(*model, options), id);
				return false;
			}
			id = model ? model->meshes.front()->GetUUID() : resource->GetUUID();
			ObjectPicker::Instance().Follow(field, id);
			return true;
		}

		void Reveal(const std::string& path)
		{
			WindowLibrary* library = ObjectPicker::Instance().library;
			if (library && !library->RevealFile(path))
				LOG(LOG_TYPE::ATTENTION, "Cannot find %s in the Library.", path.c_str());
		}
	}

	bool AssetField(const char* label, std::string& id, RESOURCE_TYPE type, bool mixed, const FieldOptions& options)
	{
		ObjectPicker& picker = ObjectPicker::Instance();
		ImGui::PushID(label);
		const ImGuiID field = ObjectPicker::Field("##Picker");
		bool changed = picker.Take(field, id, mixed);
		if (changed)
			mixed = false;

		PickerItem current;
		Resource* asset = ResourceProperties::Instance()->Find<Resource>(id.c_str());
		std::vector<PickerItem> known = options.builtin;
		if (options.items)
			known = options.items();
		const std::vector<PickerItem>::const_iterator item = std::ranges::find(known, id, &PickerItem::id);
		if (item != known.end())
			current = *item;
		else if (Accepts(asset, type, options))
			current = AssetItem(*asset);
		std::string name = current.name;
		if (mixed)
			name = "-";
		else if (id.empty())
			name = options.empty;
		else if (name.empty())
			name = "Missing " + std::string(LibraryTile::TypeName(type));

		Resource* texture = nullptr;
		ImU32 swatch = 0;
		if (!mixed && type == RESOURCE_TYPE::TEXTURE && !current.id.empty())
		{
			swatch = current.color;
			if (asset && asset->GetType() == RESOURCE_TYPE::TEXTURE)
				texture = asset;
		}
		ImGui::BeginGroup();
		const bool open = picker.IsOpen(field);
		const Press press = DrawField(name, open, 0, texture, swatch);
		const bool find = !mixed && !current.path.empty() && picker.library;
		changed |= DropAsset(field, id, type, options);
		// A single click only opens the picker when there is nothing to find.
		const bool choose = press == Press::Picker || (press == Press::Name && !find);
		if (press == Press::NameTwice && find)
			Reveal(current.path);
		else if (press == Press::Picker && open)
			picker.Accept();
		else if (choose && !open)
		{
			picker.Open(field, AssetRequest(type, options), mixed ? std::nullopt : std::optional<std::string>(id));
		}
		DrawLabel(label);
		ImGui::EndGroup();
		ImGui::PopID();
		return changed;
	}

	std::string AssetButton(const char* label, RESOURCE_TYPE type, const FieldOptions& options)
	{
		ObjectPicker& picker = ObjectPicker::Instance();
		FieldOptions button = options;
		button.optional = false;
		button.deferred = true;
		std::string id;
		ImGui::PushID(label);
		const ImGuiID field = ObjectPicker::Field("##Picker");
		picker.Take(field, id, false);
		const bool pressed = ImGui::Button(label);
		ImGui::SetItemTooltip("Choose from a list, or drop an asset here");
		DropAsset(field, id, type, button);
		if (pressed && picker.IsOpen(field))
			picker.Accept();
		else if (pressed)
			picker.Open(field, AssetRequest(type, button), std::nullopt);
		ImGui::PopID();
		return id;
	}

	// The field of a node, a component or a script, and the list that takes several of them.
	class NodeField
	{
	public:
		NodeField(const Json& objects, const std::string& kind, const std::string& type, const FieldOptions& options);
		bool Draw(const char* label, std::string& id, bool mixed);
		bool DrawCollection(Json& collection);

	private:
		std::vector<PickerItem> List() const;
		const std::vector<PickerItem>& Items();
		PickerRequest Request() const;
		// Draws the eyedropper. Returns a node that was picked in the Scene or dropped here.
		std::string TakeNode(bool batch, bool droppable);
		// Returns the ID that belongs to the node, once it is known.
		std::string Resolve(const std::string& node, const std::string& current);
		void FinishBatch(Json& collection, bool& changed);

		const Json& objects;
		const std::string& kind;
		const std::string& type;
		const FieldOptions& options;
		ReferencePick& picking = EditorProperties::Instance()->referencePick;
		std::optional<std::vector<PickerItem>> items;
		bool active = false;
	};

	NodeField::NodeField(const Json& objects, const std::string& kind, const std::string& type, const FieldOptions& options)
		: objects(objects), kind(kind), type(type), options(options)
	{
	}

	std::vector<PickerItem> NodeField::List() const
	{
		if (options.items)
			return options.items();
		if (objects.is_null())
			return SceneItems(Scripts::Snapshot(SceneProperties::Instance()->root), kind, type);
		return SceneItems(objects, kind, type);
	}

	const std::vector<PickerItem>& NodeField::Items()
	{
		if (!items)
			items = List();
		return *items;
	}

	PickerRequest NodeField::Request() const
	{
		PickerRequest request;
		std::string name = type.substr(type.rfind('.') + 1);
		if (kind == "object" || name.empty())
			name = "GameObject";
		request.title = options.title.empty() ? "Select " + name + " in Scene" : options.title;
		request.scene = true;
		request.deferred = options.deferred;
		request.items = Sorted(List(), options);
		request.refresh = [kind = kind, type = type, options = options]
		{
			const Json none;
			return Sorted(NodeField(none, kind, type, options).List(), options);
		};
		return request;
	}

	std::string NodeField::TakeNode(bool batch, bool droppable)
	{
		const ImGuiID field = ObjectPicker::Field("##Pick");
		const bool disabled = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
		if (picking.field == field && (disabled || !picking.Active()))
			picking.Cancel();
		active = picking.field == field;
		if (active)
			picking.seen = ImGui::GetFrameCount();
		std::string node;
		if (active)
			node.swap(picking.candidate);
		if (droppable && !disabled && ImGui::BeginDragDropTarget())
		{
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("Nodes"))
				node = static_cast<const char*>(payload->Data);
			ImGui::EndDragDropTarget();
		}
		ImGui::SameLine(0, 2);
		if (!PickButton(active, batch))
			return node;
		picking.Cancel();
		if (active)
			return node;
		picking.field = field;
		picking.revision = SceneProperties::Instance()->selectionRevision;
		picking.generation = ScriptUI::Scene().generation;
		picking.batch = batch;
		picking.seen = ImGui::GetFrameCount();
		for (const PickerItem& item : Items())
			picking.compatible.insert(item.node);
		return node;
	}

	std::string NodeField::Resolve(const std::string& node, const std::string& current)
	{
		std::string result;
		if (!node.empty())
		{
			const std::vector<PickerItem>& nodes = Items();
			const std::ptrdiff_t count = std::ranges::count(nodes, node, &PickerItem::node);
			if (count == 1)
				return std::ranges::find(nodes, node, &PickerItem::node)->id;
			if (count > 1)
			{
				picking.dropped = node;
				ImGui::OpenPopup("Choose instance");
			}
		}
		if (!ImGui::BeginPopup("Choose instance"))
			return result;
		ImGui::TextDisabled("Choose an instance");
		for (const PickerItem& item : Items())
		{
			if (item.node != picking.dropped)
				continue;
			ImGui::PushID(item.id.c_str());
			if (ImGui::Selectable(item.name.c_str(), current == item.id))
				result = item.id;
			ImGui::PopID();
		}
		ImGui::EndPopup();
		return result;
	}

	bool NodeField::Draw(const char* label, std::string& id, bool mixed)
	{
		ObjectPicker& picker = ObjectPicker::Instance();
		ImGui::PushID(label);
		const ImGuiID field = ObjectPicker::Field("##Picker");
		bool changed = picker.Take(field, id, mixed);
		if (changed)
			mixed = false;

		GameObject* root = SceneProperties::Instance()->root;
		GameObject* target = nullptr;
		std::string name = "Missing reference";
		if (mixed)
			name = "-";
		else if (id.empty())
			name = options.empty;
		else if (kind == "object")
		{
			target = Scripts::Find(root, id);
			if (target)
				name = target->name;
		}
		else
		{
			const std::vector<PickerItem>& nodes = Items();
			const std::vector<PickerItem>::const_iterator match = std::ranges::find(nodes, id, &PickerItem::id);
			if (match != nodes.end())
			{
				name = match->name;
				target = Scripts::Find(root, match->node);
			}
		}

		ImGui::BeginGroup();
		const bool open = picker.IsOpen(field);
		const Press press = DrawField(name, open, ImGui::GetFrameHeight() + 2);
		if (target && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			picking.Show(target->uuid);
		// A single click only opens the picker when there is nothing to find.
		const bool choose = press == Press::Picker || (press == Press::Name && !target);
		if (press == Press::NameTwice && target)
			picking.locate = target->uuid;
		else if (press == Press::Picker && open)
			picker.Accept();
		else if (choose && !open)
		{
			picker.Open(field, Request(), mixed ? std::nullopt : std::optional<std::string>(id));
		}
		const std::string node = TakeNode(false, true);
		DrawLabel(label);
		ImGui::EndGroup();
		const std::string chosen = Resolve(node, id);
		if (!chosen.empty())
		{
			id = chosen;
			changed = true;
			picker.Follow(field, id);
			if (active)
				picking.Cancel();
		}
		ImGui::PopID();
		return changed;
	}

	bool NodeField::DrawCollection(Json& collection)
	{
		ImGui::PushID("##Collection");
		const std::string node = TakeNode(true, true);
		const std::string chosen = Resolve(node, {});
		bool changed = false;
		if (!chosen.empty() && active)
			picking.choices.push_back(chosen);
		else if (!chosen.empty())
		{
			collection.push_back(chosen);
			changed = true;
		}
		if (active && picking.finish)
			FinishBatch(collection, changed);
		ImGui::PopID();
		return changed;
	}

	void NodeField::FinishBatch(Json& collection, bool& changed)
	{
		const std::vector<PickerItem>& nodes = Items();
		const bool valid = std::ranges::all_of(picking.choices, [&](const std::string& choice)
		{
			return std::ranges::find(nodes, choice, &PickerItem::id) != nodes.end();
		});
		if (valid && !picking.choices.empty())
		{
			for (const std::string& choice : picking.choices)
				collection.push_back(choice);
			changed = true;
		}
		picking.Cancel();
	}

	bool SceneField(const char* label, std::string& id, const Json& objects, const std::string& kind, const std::string& type, bool mixed,
		const FieldOptions& options)
	{
		return NodeField(objects, kind, type, options).Draw(label, id, mixed);
	}

	bool CollectionField(Json& value, const Json& objects, const Json& element)
	{
		const std::string kind = element.value("kind", "");
		const std::string type = element.value("type", "");
		if (kind == "object" || kind == "component" || kind == "script")
		{
			return NodeField(objects, kind, type, {}).DrawCollection(value);
		}
		if (kind != "resource" || (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled))
			return false;
		std::string id;
		if (!DropAsset(ObjectPicker::Field("##Collection"), id, Authoring::ResourceType(type), {}))
			return false;
		value.push_back(id);
		return true;
	}

	PickerItem NodeItem(const GameObject& node)
	{
		std::string path = node.name;
		for (const GameObject* parent = node.parent; parent; parent = parent->parent)
			path = parent->name + "/" + path;
		return {node.uuid, node.name, path, node.uuid};
	}

	std::vector<PickerItem> JointTargets(const std::vector<std::string>& owners)
	{
		GameObject* root = SceneProperties::Instance()->root;
		std::vector<PickerItem> nodes = SceneItems(Scripts::Snapshot(root), "object", "");
		std::erase_if(nodes, [&](const PickerItem& item)
		{
			return item.id == root->uuid || std::ranges::contains(owners, item.id);
		});
		return nodes;
	}

	void StoreSettings(CameraAsset& asset, const Json& settings)
	{
		ObjectPicker& picker = ObjectPicker::Instance();
		if (!picker.Trying())
		{
			asset.Store(settings);
			return;
		}
		asset.Try(settings);
		const std::string id = asset.GetUUID();
		const RESOURCE_TYPE type = asset.GetType();
		picker.WhenDone(id, [id, type, settings]
		{
			CameraAsset* target = CameraAsset::Find(id, type);
			if (!target)
				return;
			try
			{
				if (target->Stored() != settings)
					target->Store(settings);
			}
			catch (const std::exception& e)
			{
				LOG(LOG_TYPE::ERRO, "Could not save %s: %s", target->GetAssetsFile().c_str(), e.what());
			}
		});
	}
}
