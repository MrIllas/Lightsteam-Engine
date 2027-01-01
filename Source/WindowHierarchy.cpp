#include "AudioEditor.h"
#include "Tools/NlohmannUtilities.h"
#include "ModuleUI.h"
#include "SceneSettings.h"
#include "SceneFind.h"
#include "WindowHierarchy.h"
#include "PrefabEditor.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"
#include "WindowCodeEditor.h"
#include "ModuleScene.h"
#include "ModuleEditor.h"
#include "GameObject.h"
#include "Primitives.h"
#include "ComponentLight.h"
#include "ComponentScript.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentMeshRenderer.h"
#include "SceneFormat.h"
#include "LSUUID.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <map>
#include <set>

namespace
{
	using Tree = EditorHierarchy;

	ImVec4 Color(int rgb, float alpha)
	{
		return {float(rgb >> 16) / 255, float((rgb >> 8) & 255) / 255, float(rgb & 255) / 255, alpha};
	}

	// Presets without a category stay at the top of the UI menu.
	const char* InterfaceCategory(const std::string& preset)
	{
		static const std::map<std::string, const char*> categories = {{"Camera Canvas", "Canvases"}, {"Texture Canvas", "Canvases"},
			{"World Canvas", "Canvases"}, {"Inventory Grid", "Containers"}, {"List View", "Containers"}, {"Modal", "Containers"},
			{"Scroll View", "Containers"}, {"Tab Group", "Containers"}, {"Tooltip", "Containers"}, {"Window", "Containers"},
			{"Button", "Controls"}, {"Checkbox", "Controls"}, {"Dropdown", "Controls"}, {"Input Field", "Controls"},
			{"Radio Button", "Controls"}, {"Scrollbar", "Controls"}, {"Slider", "Controls"}, {"Toggle", "Controls"}, {"Health Bar", "Graphics"},
			{"Image", "Graphics"}, {"Panel", "Graphics"}, {"Progress Bar", "Graphics"}, {"Separator", "Graphics"}, {"Shape", "Graphics"},
			{"Text", "Graphics"}, {"Grid Group", "Layout"}, {"Horizontal Group", "Layout"}, {"Spacer", "Layout"}, {"Vertical Group", "Layout"}};
		const std::map<std::string, const char*>::const_iterator found = categories.find(preset);
		return found == categories.end() ? "" : found->second;
	}

	Tree::Json CopyRows(const std::vector<GameObject*>& objects)
	{
		if (objects.empty())
			return {};
		std::string root = LS_UUID::Generate();
		nlohmann::ordered_json rows = Tree::Json::array({{{"UUID", root}, {"Name", "Clipboard"}, {"Components", Tree::Json::array()}}});
		for (GameObject* object : objects)
		{
			nlohmann::ordered_json branch = Scripts::Snapshot(object);
			branch[0]["Parent_UUID"] = root;
			for (nlohmann::ordered_json& node : branch)
			{
				for (nlohmann::ordered_json& component : node["Components"])
				{
					if (component.at("Type") == CAMERA)
						component["Main_camera"] = false;
				}
				rows.push_back(std::move(node));
			}
		}
		return rows;
	}

	void InsertCopies(const Tree::Json& data, const std::vector<GameObject*>& originals, GameObject* target, const std::string& folder)
	{
		if (data.empty())
			return;
		std::unique_ptr<GameObject> copies = SceneFormat::Instantiate(data, true);
		if (!target && copies->children.size() != originals.size())
			return;
		SceneProperties::Instance()->UnselectGO();
		for (size_t i = 0; i < copies->children.size(); ++i)
		{
			GameObject* parent = target ? target : originals[i]->parent;
			GameObject* object = copies->children[i];
			object->name = Tree::UniqueName(parent, object->name);
			object->selected = true;
			object->parent = nullptr;
			parent->AddChildren(object);
			copies->children[i] = nullptr;
			if (target)
				Tree::Assign(object, folder);
		}
		copies->children.clear();
	}

	bool PrefabRoot(GameObject* object)
	{
		return ScriptUI::Scene().editingPrefab && object->parent == SceneProperties::Instance()->root;
	}
}

WindowHierarchy::WindowHierarchy(bool enabled) : Window(enabled)
{
	name = "Hierarchy";
}

void WindowHierarchy::Start()
{
	scene = SceneProperties::Instance();
	tree = &EditorProperties::Instance()->hierarchy;
}

void WindowHierarchy::Reveal(GameObject* object)
{
	if (!object)
		return;
	search.clear();
	filter = 0;
	filterKind.clear();
	selectedFolder.clear();
	scene->Select(object, false);
	anchor = reveal = object->uuid;
}

void WindowHierarchy::Build(GameObject* object, int parent, int depth, int color)
{
	const nlohmann::ordered_json& folders = Tree::Folders(object);
	using Entry = std::pair<size_t, std::string>;
	std::map<std::string, std::vector<Entry>> children;
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& idEntry : folders.items())
	{
		const std::string& id = idEntry.key();
		const nlohmann::ordered_json& data = idEntry.value();
		children[data.at("parent").get<std::string>()].emplace_back(data.at("index").get<size_t>(), id);
	}
	for (size_t i = 0; i < object->children.size(); ++i)
	{
		children[Tree::Folder(object->children[i])].emplace_back(i, "");
	}

	auto append = [&](auto& self, const std::string& folder, int owner, int level, int band) -> void
	{
		const bool group = !folder.empty();
		std::string label = group ? folders.at(folder).at("name").get<std::string>() : object->name;
		int index = int(rows.size());
		if (group)
			band = folders.at(folder).at("color");
		rows.push_back({object, folder, Tree::Key(object, folder), label, owner, level, band, children.contains(folder)});
		if (!children.contains(folder))
			return;
		std::vector<std::pair<uint64_t, std::string>>& entries = children.at(folder);
		if (!folders.empty())
		{
			std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b)
			{
				return a.first < b.first;
			});
		}
		for (std::pair<uint64_t, std::string>& atEntry : entries)
		{
			uint64_t& at = atEntry.first;
			std::string& id = atEntry.second;
			if (id.empty())
				Build(object->children[at], index, level + 1, band);
			else
				self(self, id, index, level + 1, band);
		}
	};
	append(append, {}, parent, depth, color);
}

void WindowHierarchy::Toggle(Tree::Keys& keys, const std::string& key)
{
	if (!keys.erase(key))
		keys.insert(key);
	save = true;
}

bool WindowHierarchy::MatchesComponent(const Row& row) const
{
	return !filter || (row.folder.empty() && MatchesComponent(row.object, filter, filterKind));
}

bool WindowHierarchy::MatchesComponent(GameObject* object, int filter, const std::string& filterKind)
{
	if (!filter)
		return true;
	Component* component = object->GetComponent(static_cast<CO_TYPE>(filter));
	if (!component)
		return false;
	if (filterKind.empty())
		return true;
	if (filter == SCRIPT)
	{
		const std::vector<ScriptEntry>& entries = static_cast<ComponentScript*>(component)->entries;
		return std::ranges::contains(entries, filterKind, &ScriptEntry::className);
	}
	if (filter == COLLIDERS)
	{
		const std::vector<ColliderSettings>& entries = static_cast<ComponentColliders*>(component)->entries;
		return std::ranges::contains(entries, filterKind, &ColliderSettings::shape);
	}
	if (filter == JOINTS)
	{
		const std::vector<JointSettings>& entries = static_cast<ComponentJoints*>(component)->entries;
		return std::ranges::contains(entries, filterKind, &JointSettings::shape);
	}
	return true;
}

void WindowHierarchy::ComponentFilter(GameObject* root, int& filter, std::string& filterKind, std::string& filterQuery)
{
	if (ImGui::IsWindowAppearing())
	{
		filterQuery.clear();
		ImGui::SetScrollY(0);
		ImGui::SetKeyboardFocusHere();
	}
	ImGui::SetNextItemWidth(-1);
	const bool enter = ImGui::InputTextWithHint("##Type", "Component or script class...", &filterQuery, ImGuiInputTextFlags_EnterReturnsTrue);
	if (ImGui::MenuItem("All", nullptr, !filter))
	{
		filter = NONE;
		filterKind.clear();
	}
	auto compact = [](std::string value)
	{
		std::erase(value, ' ');
		return value;
	};
	const std::string query = compact(filterQuery);
	auto matches = [&](const std::string& label)
	{
		return query.empty() || ImStristr(compact(label).c_str(), nullptr, query.c_str(), nullptr) != nullptr;
	};
	bool found = false;
	auto option = [&](CO_TYPE type, const std::string& label, const std::string& kind = "")
	{
		if (!matches(label))
			return;
		if (ImGui::MenuItem(label.c_str(), nullptr, filter == type && filterKind == kind) || (enter && !found && !query.empty()))
		{
			filter = type;
			filterKind = kind;
			ImGui::CloseCurrentPopup();
		}
		found = true;
	};
	for (int i = TRANSFORM; i < LAST; ++i)
	{
		CO_TYPE type = static_cast<CO_TYPE>(i);
		if (type == RETIRED_MATERIAL || type == TESTING)
			continue;
		std::string label = ComponentTypeToString(type);
		if (type >= UI_CANVAS && type <= UI_LISTVIEW)
			label = "UI / " + label;
		option(type, label);
		if (type == COLLIDERS)
		{
			for (const char* shape : ComponentColliders::shapes)
				option(type, shape, shape);
		}
		if (type == JOINTS)
		{
			for (const char* shape : ComponentJoints::shapes)
				option(type, shape, shape);
		}
	}
	std::set<std::string> classes;
	auto collect = [&](auto& self, GameObject* node) -> void
	{
		if (ComponentScript* scripts = node->GetComponent<ComponentScript>(SCRIPT))
		{
			for (const ScriptEntry& entry : scripts->entries)
			{
				if (!entry.className.empty() && matches(entry.className))
					classes.insert(entry.className);
			}
		}
		for (GameObject* child : node->children)
			self(self, child);
	};
	collect(collect, root);
	if (!classes.empty())
		ImGui::SeparatorText("Script classes");
	ImGui::PushID("Classes");
	for (const std::string& name : classes)
		option(SCRIPT, name, name);
	ImGui::PopID();
	if (!found)
		ImGui::TextDisabled("No matching types");
}

void WindowHierarchy::Toolbar()
{
	ImGuiIO& io = ImGui::GetIO();
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F))
		ImGui::SetKeyboardFocusHere();
	ImGuiStyle& style = ImGui::GetStyle();
	const float width = ImGui::GetContentRegionAvail().x;
	const float button = ImGui::GetFontSize() + 2 * style.FramePadding.x + style.ItemSpacing.x;
	const bool narrow = width < button * 3 + ImGui::CalcTextSize("Search Hierarchy...").x + 24;
	bool expand = false;
	bool collapse = false;
	ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::SetNextItemWidth((std::max)(24.f, width - button * (narrow ? 1 : 3)));
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {style.FramePadding.x + ImGui::GetFontSize() + 4, style.FramePadding.y});
	ImGui::InputTextWithHint("##Find", narrow ? "Search" : "Search Hierarchy...", &search);
	ImGui::PopStyleVar();
	if (ImTextureID icon = ImGui::GetLabelIcon("Hierarchy.search"))
	{
		float size = ImGui::GetFontSize();
		float top = pos.y + style.FramePadding.y;
		ImGui::GetWindowDrawList()->AddImage(
			icon, {pos.x + 4, top}, {pos.x + 4 + size, top + size}, {0, 0}, {1, 1}, ImGui::GetColorU32(ImGuiCol_TextDisabled));
	}
	ImGui::SameLine();
	if (ImGui::ToggleButton("Filter", filter != 0, ImGui::GetLabelIcon("Hierarchy.filter"), style.FramePadding.y))
	{
		ImGui::OpenPopup("Component filter");
	}
	ImGui::SetItemTooltip("Filter by component or script class");
	const float font = ImGui::GetFontSize();
	ImGui::SetNextWindowSizeConstraints({18 * font, 0}, {32 * font, 22 * font});
	if (ImGui::BeginPopup("Component filter"))
	{
		if (narrow)
		{
			ImGui::Separator();
			expand = ImGui::MenuItem("Expand All");
			collapse = ImGui::MenuItem("Collapse All");
		}
		ComponentFilter(scene->root, filter, filterKind, filterQuery);
		ImGui::EndPopup();
	}
	if (!narrow)
	{
		ImGui::SameLine();
		expand = ImGui::IconButton("Hierarchy.chevrons-down", "Expand all");
		ImGui::SameLine();
		collapse = ImGui::IconButton("Hierarchy.chevrons-up", "Collapse all");
	}
	if (filter)
	{
		ImGui::BeginGroup();
		const std::string label = filterKind.empty() ? ComponentTypeToString(static_cast<CO_TYPE>(filter)) : filterKind;
		if (ImGui::SmallButton("Clear##ComponentFilter"))
		{
			filter = NONE;
			filterKind.clear();
		}
		ImGui::SameLine();
		ImGui::TextWrapped("%s", label.c_str());
		ImGui::EndGroup();
	}
	if (expand)
	{
		tree->collapsed.clear();
		save = true;
	}
	if (collapse)
	{
		for (WindowHierarchy::Row& row : rows)
		{
			if (row.branch && row.depth)
				tree->collapsed.insert(row.key);
		}
		save = true;
	}
}

void WindowHierarchy::Select(int index, bool toggle, bool range)
{
	WindowHierarchy::Row& row = rows[index];
	std::vector<WindowHierarchy::Row>::iterator first = std::ranges::find(rows, anchor, &Row::key);
	if (!toggle)
		scene->UnselectGO();
	selectedFolder.clear();
	if (range && first != rows.end())
	{
		int start = int(first - rows.begin());
		for (int i = (std::min)(start, index); i <= (std::max)(start, index); ++i)
		{
			const WindowHierarchy::Row& candidate = rows[i];
			if (candidate.visible && candidate.match && candidate.folder.empty() && candidate.depth)
			{
				candidate.object->selected = true;
			}
		}
		if (row.match && row.folder.empty() && row.depth)
			scene->SetSelected(row.object, true);
	}
	else if (!row.folder.empty())
	{
		selectedFolder = row.key;
		for (GameObject* child : row.object->children)
		{
			if (Tree::Contains(row.object, Tree::Folder(child), row.folder))
				child->selected = true;
		}
	}
	else
	{
		scene->SetSelected(row.object, !toggle || !row.object->selected);
	}
	if (!range)
		anchor = row.key;
	GameObject* selected = scene->GetSelectedGO();
	previous = selected ? selected->uuid : "";
}

void WindowHierarchy::Rename(const Row& row)
{
	ImGui::SetNextItemWidth(-1);
	if (startRename)
		ImGui::SetKeyboardFocusHere();
	const bool enter = ImGui::InputText("##Rename", &draft, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		rename.clear();
	else if (enter || (!startRename && ImGui::IsItemDeactivated()))
	{
		if (draft.find_first_not_of(" \t") != draft.npos && !tree->Inherited(row.object, row.folder, tree->locked))
		{
			if (row.folder.empty())
				row.object->name = draft;
			else
				row.object->editorData["folders"][row.folder]["name"] = draft;
		}
		rename.clear();
	}
	startRename = false;
}

void WindowHierarchy::DrawRow(int index)
{
	WindowHierarchy::Row& row = rows[index];
	GameObject* object = row.object;
	ImDrawList* draw = ImGui::GetWindowDrawList();
	ImVec2 pos = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x;
	const float height = ImGui::GetFrameHeight();
	const float indent = ImGui::HierarchyIndent();
	const float x = pos.x + row.depth * indent;
	const float y = pos.y + height * .5f;
	const bool group = !row.folder.empty();
	const bool selected = group ? selectedFolder == row.key : object->selected;
	const bool open = !tree->collapsed.contains(row.key) || filter || !search.empty();
	const bool hidden = tree->Inherited(object, row.folder, tree->hidden);
	const bool locked = tree->Inherited(object, row.folder, tree->locked);
	ImGui::PushID(row.key.c_str());
	if (row.key == reveal)
	{
		ImGui::SetScrollFromPosY(ImGui::GetCursorPosY() + height * .5f);
		reveal.clear();
	}
	if (!ImGui::IsRectVisible({width, height}) && rename != row.key && ImGui::GetActiveID() != ImGui::GetID("Row"))
	{
		ImGui::Dummy({width, height});
		ImGui::PopID();
		return;
	}
	ImGui::DrawHierarchyGuides(pos, row.depth);
	auto drawBackground = [&]
	{
		if (row.color < 0)
			return;
		float right = pos.x + width;
		for (int i = index; i >= 0; i = rows[i].parent)
		{
			WindowHierarchy::Row& band = rows[i];
			if (band.folder.empty())
				continue;
			float left = pos.x + band.depth * indent;
			draw->AddRectFilled({left, pos.y}, {right, pos.y + height}, ImGui::GetColorU32(Color(band.color, i == index ? .30f : .10f)));
			draw->AddRectFilled({left, pos.y}, {left + 2, pos.y + height}, ImGui::GetColorU32(Color(band.color, .8f)));
			right = left;
		}
	};
	if (rename == row.key)
	{
		drawBackground();
		ImGui::SetCursorScreenPos({x + indent, pos.y});
		Rename(row);
		ImGui::PopID();
		return;
	}
	ImGui::InvisibleButton("Row", {(std::max)(1.f, width), height});
	const bool hover = ImGui::IsItemHovered();
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos;
	const ImVec2 end(pos.x + width, pos.y + height);
	const float actions = end.x - 2 * height;
	if (selected || hover)
	{
		draw->AddRectFilled(pos, end, ImGui::GetColorU32(selected ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered));
	}
	drawBackground();
	ImU32 tint = ImGui::GetColorU32(!object->active || hidden ? ImGuiCol_TextDisabled : ImGuiCol_Text);
	if (object->prefab.contains("Missing") && !group)
		tint = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
	if (row.branch)
		ImGui::DrawHierarchyArrow({x, pos.y}, tint, open);
	const char* icon = group ? (open ? "Hierarchy.folder-open" : "Hierarchy.folder") : SceneSettings::ObjectIcon(object);
	float start = x + indent;
	if (ImTextureID image = ImGui::GetLabelIcon(icon))
	{
		draw->AddImage(image, {start, pos.y + 3}, {start + height - 6, end.y - 3}, {0, 0}, {1, 1}, tint);
	}
	const bool show = hover || hidden || locked;
	std::string label = row.label;
	if (!row.depth && sceneDirty && sceneDirty())
		label += "*";
	draw->PushClipRect(pos, {show ? actions : end.x, end.y}, true);
	draw->AddText({start + height, y - ImGui::GetFontSize() * .5f}, tint, label.c_str());
	draw->PopClipRect();
	if (show)
	{
		auto button = [&](float left, const char* symbol, Tree::Keys& keys, const char* tooltip)
		{
			const bool hovered = hover && mouse.x >= left && mouse.x < left + height;
			const ImRect bounds({left + 1, pos.y + 1}, {left + height - 1, end.y - 1});
			const ImU32 color = ImGui::DrawToggleFrame(bounds, keys.contains(row.key), hovered, ImGui::IsItemActive());
			if (ImTextureID image = ImGui::GetLabelIcon(symbol))
			{
				draw->AddImage(image, {left + 3, pos.y + 3}, {left + height - 3, end.y - 3}, {0, 0}, {1, 1}, color);
			}
			if (hovered)
			{
				ImGui::SetTooltip("%s", tooltip);
				if (ImGui::IsItemClicked())
					Toggle(keys, row.key);
			}
		};
		button(actions, hidden ? "Hierarchy.eye-off" : "Hierarchy.eye", tree->hidden, "Toggle Scene visibility");
		button(actions + height, locked ? "Hierarchy.lock" : "Hierarchy.lock-open", tree->locked, "Toggle editing lock");
	}
	if (!marquee && ImGui::IsItemClicked(ImGuiMouseButton_Right))
	{
		context = row.key;
		if (!selected || !selectedFolder.empty())
			Select(index, false, false);
	}
	if (ImGui::IsItemClicked() && mouse.x < actions && !marquee)
	{
		if (row.branch && mouse.x >= x && mouse.x < start)
			Toggle(tree->collapsed, row.key);
		else if (!selected || io.KeyCtrl || io.KeyShift)
			Select(index, io.KeyCtrl, io.KeyShift);
	}
	if (hover && ImGui::IsMouseReleased(0) && !io.KeyShift && !io.KeyCtrl && !marquee && mouse.x >= start && mouse.x < actions &&
		ImGui::IsItemDeactivated() && !ImGui::IsMouseDragPastThreshold(0))
	{
		Select(index, false, false);
	}
	if (!ScriptUI::Scene().Playing() && !marquee)
		Drag(index);
	ImGui::PopID();
}

void WindowHierarchy::OrderFolders(int target, bool below, const std::string& movedFolder, const std::vector<GameObject*>& moved)
{
	const int level = rows[target].parent;
	GameObject* owner = rows[level].object;
	if (Tree::Folders(owner).empty())
		return;
	nlohmann::ordered_json& folders = owner->editorData.at("folders");
	std::map<GameObject*, size_t> positions;
	for (size_t i = 0; i < owner->children.size(); ++i)
	{
		positions[owner->children[i]] = i;
	}

	Tree::Json ordered = Tree::Json::object();
	std::vector<std::string> pendingFolders;
	auto flush = [&](size_t position)
	{
		for (const std::string& id : pendingFolders)
		{
			ordered[id] = folders.at(id);
			ordered[id]["index"] = position;
		}
		pendingFolders.clear();
	};
	auto insert = [&]
	{
		if (!movedFolder.empty())
			pendingFolders.push_back(movedFolder);
		else
			flush(positions.at(moved.front()));
	};
	for (int i = level + 1; i < int(rows.size()) && rows[i].depth > rows[level].depth; ++i)
	{
		const WindowHierarchy::Row& row = rows[i];
		if (row.parent != level)
			continue;
		if (i == target && !below)
			insert();
		if (!row.folder.empty())
		{
			if (row.folder != movedFolder)
				pendingFolders.push_back(row.folder);
		}
		else if (!std::ranges::contains(moved, row.object))
			flush(positions.at(row.object));
		if (i == target && below)
			insert();
	}
	flush(owner->children.size());
	for (const NlohmannUtilities::Item<nlohmann::ordered_json>& idEntry : folders.items())
	{
		const std::string& id = idEntry.key();
		nlohmann::ordered_json& data = idEntry.value();
		if (!ordered.contains(id))
			ordered[id] = data;
	}
	folders = std::move(ordered);
}

void WindowHierarchy::Drag(int index)
{
	WindowHierarchy::Row& row = rows[index];
	GameObject* object = row.object;
	const ImVec2 min = ImGui::GetItemRectMin();
	const ImVec2 max = ImGui::GetItemRectMax();
	if (!marquee && row.depth && !PrefabRoot(object) && !tree->Inherited(object, row.folder, tree->locked) && ImGui::BeginDragDropSource())
	{
		const char* type = row.folder.empty() ? "Nodes" : "HierarchyFolder";
		ImGui::SetDragDropPayload(type, row.key.c_str(), row.key.size() + 1);
		ImGui::TextUnformatted(row.label.c_str());
		ImGui::EndDragDropSource();
	}
	if (!ImGui::BeginDragDropTarget())
		return;
	const ImGuiPayload* payload = ImGui::GetDragDropPayload();
	if (payload && payload->IsDataType("ContentBrowserItem") && !tree->Inherited(object, row.folder, tree->locked))
	{
		if (ImGui::AcceptDragDropPayload("ContentBrowserItem"))
		{
			AudioEditor::Drop(object, static_cast<const char*>(payload->Data));
			PrefabEditor::Drop(static_cast<const char*>(payload->Data), object, row.folder);
		}
	}
	else if (payload && (payload->IsDataType("Nodes") || payload->IsDataType("HierarchyFolder")))
	{
		const float ratio = (ImGui::GetIO().MousePos.y - min.y) / (max.y - min.y);
		const bool above = row.depth && ratio < .25f;
		const bool below = row.depth && ratio > .75f;
		const bool insert = above || below;
		GameObject* parent = insert ? rows[row.parent].object : object;
		std::string folder = insert ? rows[row.parent].folder : row.folder;
		ImU32 color = ImGui::GetColorU32(ImGuiCol_TextLink);
		float y = above ? min.y : max.y;
		if (insert)
			ImGui::GetWindowDrawList()->AddLine({min.x, y}, {max.x, y}, color, 2);
		else
			ImGui::GetWindowDrawList()->AddRect(min, max, color);
		const ImGuiPayload* delivered = ImGui::AcceptDragDropPayload(payload->DataType, ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
		if (delivered && !tree->Inherited(parent, folder, tree->locked) && !(ScriptUI::Scene().editingPrefab && !parent->parent))
		{
			std::vector<GameObject*>& children = parent->children;
			size_t at = children.size();
			if (insert)
			{
				if (row.folder.empty())
					at = size_t(std::ranges::find(children, object) - children.begin());
				else
					at = Tree::Folders(object).at(row.folder).at("index").get<size_t>();
				if (below && row.folder.empty())
					++at;
			}
			std::string key(static_cast<const char*>(delivered->Data));
			if (delivered->IsDataType("HierarchyFolder"))
			{
				std::vector<WindowHierarchy::Row>::iterator source = std::ranges::find(rows, key, &Row::key);
				if (source != rows.end() && source->object == parent && row.key != key && !Tree::Contains(parent, folder, source->folder))
				{
					nlohmann::ordered_json& data = parent->editorData["folders"][source->folder];
					data["parent"] = folder;
					data["index"] = at;
					if (insert)
						OrderFolders(index, below, source->folder, {});
				}
			}
			else
			{
				GameObject* source = Scripts::Find(scene->root, key);
				if (source && !PrefabRoot(source))
				{
					std::vector<GameObject*> moving = source->selected ? Tree::Selection(true) : std::vector<GameObject*>{source};
					while (at < children.size() && std::ranges::contains(moving, children[at]))
						++at;
					GameObject* before = at < children.size() ? children[at] : nullptr;
					if (!folder.empty() &&
						std::ranges::any_of(moving, [parent](GameObject* node)
					{
						return node->parent != parent;
					}))
					{
						LOG(LOG_TYPE::ATTENTION, "Folders can only group siblings.");
					}
					else if (!insert && !folder.empty())
					{
						for (GameObject* node : moving)
						{
							if (!tree->Protected(node))
								Tree::Assign(node, folder);
						}
					}
					else if (!Tree::Move(moving, parent, folder, before))
					{
						LOG(LOG_TYPE::ATTENTION, "Cannot move this selection. Check locks, cycles and parent transforms.");
					}
					else if (insert)
						OrderFolders(index, below, {}, moving);
				}
			}
		}
	}
	ImGui::EndDragDropTarget();
}

void WindowHierarchy::Group(const Row& row, bool selection)
{
	std::vector<GameObject*> objects = Tree::Selection(true);
	GameObject* owner = row.object;
	std::string folder = row.folder;
	if (selection)
	{
		if (objects.empty())
			return;
		owner = objects.front()->parent;
		folder = Tree::Folder(objects.front());
		for (GameObject* object : objects)
		{
			if (!owner || object->parent != owner || tree->Protected(object) || PrefabRoot(object))
			{
				LOG(LOG_TYPE::ATTENTION, "Choose unlocked siblings to group.");
				return;
			}
			if (Tree::Folder(object) != folder)
				folder.clear();
		}
	}
	if (tree->Inherited(owner, folder, tree->locked) || (ScriptUI::Scene().editingPrefab && !owner->parent))
		return;
	draft = "Folder";
	int number = 1;
	auto exists = [&](const nlohmann::ordered_json& data)
	{
		return data.at("parent") == folder && data.at("name") == draft;
	};
	while (std::ranges::any_of(Tree::Folders(owner), exists))
	{
		draft = "Folder (" + std::to_string(number++) + ")";
	}
	std::string id = Tree::AddFolder(owner, folder, draft);
	if (selection)
	{
		owner->editorData["folders"][id]["index"] = size_t(std::ranges::find(owner->children, objects.front()) - owner->children.begin());
		for (GameObject* object : objects)
		{
			Tree::Assign(object, id);
		}
	}
	else
		scene->UnselectGO();
	tree->collapsed.erase(Tree::Key(owner, folder));
	search.clear();
	filter = 0;
	filterKind.clear();
	GameObject* selected = scene->GetSelectedGO();
	previous = selected ? selected->uuid : "";
	selectedFolder = rename = reveal = Tree::Key(owner, id);
	startRename = true;
	save = true;
}

void WindowHierarchy::Copy(bool cut)
{
	cutIds.clear();
	clipboard.clear();
	copiedScene = scene->root->uuid;
	std::vector<GameObject*> objects = Tree::Selection(true);
	std::erase_if(objects, [](GameObject* object)
	{
		return !object->parent || PrefabRoot(object);
	});
	if (cut)
	{
		for (GameObject* object : objects)
		{
			cutIds.push_back(object->uuid);
		}
	}
	else
		clipboard = CopyRows(objects);
}

void WindowHierarchy::Paste(GameObject* parent, const std::string& folder)
{
	if (!parent || tree->Inherited(parent, folder, tree->locked) || (ScriptUI::Scene().editingPrefab && !parent->parent))
		return;
	if (!cutIds.empty())
	{
		if (copiedScene != scene->root->uuid)
			return;
		std::vector<GameObject*> moving;
		for (std::string& id : cutIds)
		{
			GameObject* object = Scripts::Find(scene->root, id);
			if (!object || PrefabRoot(object) || (!folder.empty() && object->parent != parent))
				return;
			moving.push_back(object);
		}
		if (Tree::Move(moving, parent, folder, nullptr))
			cutIds.clear();
		return;
	}
	if (clipboard.empty())
		return;
	selectedFolder.clear();
	InsertCopies(clipboard, {}, parent, folder);
}

void WindowHierarchy::Remove(bool contents, const Row& row)
{
	if (tree->Inherited(row.object, row.folder, tree->locked))
		return;
	std::vector<GameObject*> objects = Tree::Selection(true);
	if (!row.folder.empty())
	{
		objects.clear();
		for (GameObject* child : row.object->children)
		{
			if (Tree::Contains(row.object, Tree::Folder(child), row.folder))
				objects.push_back(child);
		}
	}
	for (GameObject* object : objects)
	{
		if (!object->parent || PrefabRoot(object) || tree->Protected(object))
			return;
	}
	if (!row.folder.empty())
	{
		if (contents)
		{
			std::vector<std::string> nested;
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& idEntry : Tree::Folders(row.object).items())
			{
				const std::string& id = idEntry.key();
				if (Tree::Contains(row.object, id, row.folder))
					nested.push_back(id);
			}
			for (std::string& id : nested)
			{
				Tree::Dissolve(row.object, id);
			}
		}
		else
			Tree::Dissolve(row.object, row.folder);
		selectedFolder.clear();
		if (!contents)
			return;
	}
	for (GameObject* object : objects)
	{
		object->parent->RemoveChildren(object);
		delete object;
	}
}

void WindowHierarchy::FolderColor(const Row& row)
{
	nlohmann::ordered_json& color = row.object->editorData["folders"][row.folder]["color"];
	int current = color.get<int>();
	int column = 0;
	auto swatch = [&](int rgb)
	{
		ImGui::PushID(rgb);
		if (column++ % 6)
			ImGui::SameLine();
		if (ImGui::ColorButton("##Color", Color(rgb, 1.f)))
		{
			color = rgb;
			ImGui::CloseCurrentPopup();
		}
		ImGui::PopID();
	};
	for (int rgb : Tree::palette)
	{
		swatch(rgb);
	}
	for (int rgb : tree->savedColors)
	{
		swatch(rgb);
	}
	ImGui::Separator();
	ImVec4 custom = Color(current, 1.f);
	ImGui::SetNextItemWidth(ImGui::GetFrameHeight() * 7);
	if (ImGui::ColorEdit3("##Custom", &custom.x, ImGuiColorEditFlags_DisplayHex))
	{
		current = (IM_F32_TO_INT8_SAT(custom.x) << 16) | (IM_F32_TO_INT8_SAT(custom.y) << 8) | IM_F32_TO_INT8_SAT(custom.z);
		color = current;
	}
	if (std::ranges::contains(Tree::palette, current))
		return;
	bool saved = std::ranges::contains(tree->savedColors, current);
	if (ImGui::MenuItem(saved ? "Remove Saved Color" : "Save Color"))
	{
		if (saved)
			std::erase(tree->savedColors, current);
		else
			tree->savedColors.push_back(current);
		tree->SaveColors();
	}
}

void WindowHierarchy::Commands(const Row& row, bool menu, SceneFind* find)
{
	ImGuiIO& io = ImGui::GetIO();
	const bool folder = !row.folder.empty();
	bool writable = !tree->Inherited(row.object, row.folder, tree->locked);
	bool movable = writable && row.depth && !PrefabRoot(row.object);
	auto action = [&](const char* title, const char* shortcut, ImGuiKey key, bool available, bool ctrl = true, bool shift = false)
	{
		if (menu)
			return ImGui::MenuItem(title, shortcut, false, available);
		return available && io.KeyCtrl == ctrl && io.KeyShift == shift && ImGui::IsKeyPressed(key, false);
	};
	if (action("Rename", "Ctrl+2", ImGuiKey_2, writable))
	{
		if (find)
			find->Rename(row.object);
		else
		{
			rename = row.key;
			draft = row.label;
			startRename = true;
		}
	}
	if (action("Duplicate", "Ctrl+D", ImGuiKey_D, movable && !folder))
	{
		std::vector<GameObject*> selected = Tree::Selection(true);
		for (GameObject* object : selected)
		{
			if (!object->parent || PrefabRoot(object) || tree->Protected(object))
				return;
		}
		InsertCopies(CopyRows(selected), selected, nullptr, {});
	}
	if (menu)
		ImGui::Separator();
	if (action("Cut", "Ctrl+X", ImGuiKey_X, movable && !folder))
		Copy(true);
	if (action("Copy", "Ctrl+C", ImGuiKey_C, row.depth && !folder))
		Copy(false);
	if (action("Paste", "Ctrl+V", ImGuiKey_V, writable && (!clipboard.empty() || !cutIds.empty())))
		Paste(row.object, row.folder);
	if (menu)
		ImGui::Separator();
	if (!find && action("Group into Folder", "Ctrl+G", ImGuiKey_G, movable && !folder))
		Group(row, true);
	if (!find && action("Dissolve Folder", "Ctrl+Shift+G", ImGuiKey_G, writable && folder, true, true))
		Remove(false, row);
	if (action("Focus", "F", ImGuiKey_F, true, false))
		Tree::Focus();
	if (menu)
	{
		if (ImGui::MenuItem("Hide in Scene", nullptr, tree->hidden.contains(row.key)))
			Toggle(tree->hidden, row.key);
		if (ImGui::MenuItem("Lock", nullptr, tree->locked.contains(row.key)))
			Toggle(tree->locked, row.key);
		if (folder && writable && ImGui::BeginMenu("Folder Color"))
		{
			FolderColor(row);
			ImGui::EndMenu();
		}
		if (!folder && ImGui::MenuItem("Save as Prefab...", nullptr, false, movable))
		{
			FileSystemProperties* fs = FileSystemProperties::Instance();
			ProjectFolder* current = fs->currentFolder;
			PrefabEditor::SaveAs(*row.object, current && !current->ReadOnly() ? *current : *fs->rootFolder);
		}
		ImGui::Separator();
		if (folder && ImGui::MenuItem("Delete Folder and Contents", nullptr, false, writable))
		{
			pending = [this, row]
			{
				Remove(true, row);
			};
		}
	}
	if (action("Delete", "Del", ImGuiKey_Delete, movable, false))
		pending = [this, row]
		{
			Remove(false, row);
		};
}

void WindowHierarchy::Menu(const Row& row, SceneFind* find)
{
	const bool disabled = tree->Inherited(row.object, row.folder, tree->locked) || (ScriptUI::Scene().editingPrefab && !row.depth);
	ImGui::BeginDisabled(disabled);
	CreateMenu(row.object, row.folder);
	if (!find && ImGui::MenuItem("Create Folder"))
		Group(row, false);
	ImGui::EndDisabled();
	ImGui::Separator();
	Commands(row, true, find);
}

void WindowHierarchy::SceneActions(ModuleEditor& editor, bool menu)
{
	if (!scene->root || scene->loadSceneRequest)
		return;
	ModuleScene& document = ScriptUI::Scene();
	if (!menu && (document.Playing() || !rename.empty()))
		return;
	GameObject* object = scene->GetSelectedGO();
	if (menu && object)
	{
		ImGui::SeparatorText(object->name.c_str());
		if (ImGui::MenuItem("Inspect"))
			editor.ShowInspector();
		if (document.Playing() && ImGui::MenuItem("Focus", "F"))
			Tree::Focus();
	}
	if (!object)
	{
		GameObject* parent = scene->root;
		if (document.editingPrefab && parent->children.size() == 1)
			parent = parent->children.front();
		if (document.Playing() || tree->Locked(parent) || (document.editingPrefab && !parent->parent))
		{
			if (menu)
				ImGui::CloseCurrentPopup();
			return;
		}
		if (menu)
			CreateMenu(parent);
		const bool canPaste = !clipboard.empty() || !cutIds.empty();
		bool paste = false;
		if (menu)
			paste = ImGui::MenuItem("Paste", "Ctrl+V", false, canPaste);
		else if (canPaste)
			paste = ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V);
		if (paste)
			Paste(parent, {});
		return;
	}
	if (document.Playing())
		return;

	// Scene actions share the Hierarchy clipboard, lock checks and edit commands
	// even when the Hierarchy has never been opened.
	const Row row{object, {}, object->uuid, object->name, -1, object->parent ? 1 : 0, -1, !object->children.empty()};
	if (menu)
	{
		std::vector<GameObject*> moving = Tree::Selection(true);
		std::erase(moving, object);
		if (!moving.empty() && ImGui::MenuItem("Parent others to this node", nullptr, false, !tree->Locked(object)))
		{
			if (std::ranges::any_of(moving, PrefabRoot) || !Tree::Move(moving, object, {}, nullptr))
			{
				LOG(LOG_TYPE::ATTENTION, "Cannot move this selection. Check locks, cycles and parent transforms.");
			}
		}
		for (GameObject* parent = object; parent; parent = parent->parent)
		{
			if (parent->prefab.is_null())
				continue;
			if (ImGui::BeginMenu("Prefab", !tree->Protected(parent)))
			{
				PrefabEditor::Inspector(*object);
				ImGui::EndMenu();
			}
			break;
		}
		ImGui::Separator();
		Menu(row, &editor.Find());
	}
	else
		Commands(row, false, &editor.Find());
	FinishCommands();
}

void WindowHierarchy::FinishCommands()
{
	if (pending)
		std::exchange(pending, {})();
	if (save)
	{
		tree->Save();
		save = false;
	}
}

const std::vector<WindowHierarchy::Creation>& WindowHierarchy::Creations()
{
	if (!creations.empty())
		return creations;
	creations.push_back({"", "Empty Node", [](GameObject* parent)
	{
		parent->AddChildren(new GameObject("Empty Node", false));
	}});
	creations.push_back({"", "Spatial Node", [](GameObject* parent)
	{
		parent->AddChildren(new GameObject("Spatial Node"));
	}});
	auto addAudio = [this](const char* label, CO_TYPE type)
	{
		creations.push_back({"Audio", label, [label, type](GameObject* parent)
		{
			GameObject* node = new GameObject(label);
			node->CreateComponent(type);
			parent->AddChildren(node);
		}});
	};
	addAudio("Audio Listener", AUDIO_LISTENER);
	addAudio("Audio Source", AUDIO_SOURCE);
	addAudio("Music Player", MUSIC_PLAYER);
	for (LightType type : {LightType::Directional, LightType::Point, LightType::Spot, LightType::Area})
	{
		const char* label = LightSettings::TypeName(type);
		creations.push_back({"Light Node", label, [label, type](GameObject* parent)
		{
			GameObject* node = new GameObject(std::string(label) + " Light");
			ComponentLight* light = static_cast<ComponentLight*>(node->CreateComponent(LIGHT));
			light->settings.type = type;
			parent->AddChildren(node);
		}});
	}
	for (Primitives::Shape shape : Primitives::shapes)
	{
		creations.push_back({"Primitives", shape.name, [shape](GameObject* parent)
		{
			Primitives::Place(shape, parent);
		}});
	}
	std::vector<std::string> presets = UI::Presets();
	std::ranges::sort(presets, [](const std::string& left, const std::string& right)
	{
		const int order = strcmp(InterfaceCategory(left), InterfaceCategory(right));
		return order == 0 ? left < right : order < 0;
	});
	for (const std::string& preset : presets)
	{
		creations.push_back({"UI", preset, [preset](GameObject* parent)
		{
			GameObject* node = UI::Create(parent, preset);
			SceneProperties::Instance()->Select(node, false);
		}, InterfaceCategory(preset)});
	}
	creations.push_back({"", "Camera Node", [](GameObject* parent)
	{
		GameObject* node = new GameObject("Camera Node");
		node->CreateComponent(CAMERA);
		node->CreateComponent(AUDIO_LISTENER);
		parent->AddChildren(node);
	}});
	if (createEmber)
		creations.push_back({"", "Ember", createEmber});
	creations.push_back({"", "Mesh Node", [](GameObject* parent)
	{
		GameObject* node = new GameObject("Mesh Node");
		ComponentMeshRenderer* renderer = static_cast<ComponentMeshRenderer*>(node->CreateComponent(MESH_RENDERER));
		renderer->AssignMaterial(Primitives::DefaultMaterial());
		parent->AddChildren(node);
	}});
	return creations;
}

void WindowHierarchy::CreateMenu(GameObject* parent, const std::string& folder)
{
	if (!ImGui::BeginMenu("New"))
		return;
	const size_t count = parent->children.size();
	const std::vector<WindowHierarchy::Creation>& items = Creations();
	for (size_t i = 0; i < items.size();)
	{
		const char* group = items[i].group;
		const bool nested = *group != 0;
		if (i && nested != (*items[i - 1].group != 0))
			ImGui::Separator();
		const bool open = !nested || ImGui::BeginMenu(group);
		do
		{
			const char* category = items[i].category;
			const bool categorized = *category != 0;
			if (open && categorized && !*items[i - 1].category)
				ImGui::Separator();
			const bool categoryOpen = open && (!categorized || ImGui::BeginMenu(category));
			do
			{
				const Creation& item = items[i++];
				if (categoryOpen && ImGui::MenuItem(item.name.c_str()))
					item.create(parent);
			} while (i < items.size() && strcmp(items[i].group, group) == 0 && strcmp(items[i].category, category) == 0);
			if (categoryOpen && categorized)
				ImGui::EndMenu();
		} while (i < items.size() && strcmp(items[i].group, group) == 0);
		if (open && nested)
			ImGui::EndMenu();
	}
	ImGui::EndMenu();
	if (parent->children.size() > count)
	{
		GameObject* object = parent->children.back();
		Tree::Assign(object, folder);
		tree->collapsed.erase(Tree::Key(parent, folder));
		scene->Select(object, false);
		selectedFolder.clear();
	}
}

void WindowHierarchy::Marquee()
{
	const ImVec2 cursor = ImGui::GetCursorScreenPos();
	const ImVec2 mousePosition = ImGui::GetMousePos();
	if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(0))
	{
		float top = cursor.y;
		for (WindowHierarchy::Row& row : rows)
		{
			if (!row.visible)
				continue;
			top += ImGui::GetFrameHeight();
			if (mousePosition.y < top)
			{
				if (mousePosition.x >= cursor.x + row.depth * ImGui::GetFrameHeight() * .74f)
					return;
				break;
			}
		}
		origin = ImGui::GetMousePos();
		marquee = true;
		initial.clear();
		if (ImGui::GetIO().KeyCtrl)
		{
			for (GameObject* object : Tree::Selection())
			{
				initial.insert(object->uuid);
			}
		}
		else
			scene->UnselectGO();
		selectedFolder.clear();
	}
	if (!ImGui::IsMouseDown(0))
		marquee = false;
	if (!marquee || !ImGui::IsMouseDragging(0))
		return;
	ImVec2 mouse = ImGui::GetMousePos();
	ImRect rect(ImMin(origin, mouse), ImMax(origin, mouse));
	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(rect.Min, rect.Max, ImGui::GetColorU32(ImGuiCol_HeaderActive, .35f));
	draw->AddRect(rect.Min, rect.Max, ImGui::GetColorU32(ImGuiCol_TextLink));
	float y = ImGui::GetCursorScreenPos().y;
	for (WindowHierarchy::Row& row : rows)
	{
		if (!row.visible)
			continue;
		float next = y + ImGui::GetFrameHeight();
		if (row.depth && row.folder.empty())
		{
			row.object->selected = initial.contains(row.key) || (row.match && next >= rect.Min.y && y <= rect.Max.y);
		}
		y = next;
	}
}

void WindowHierarchy::Update()
{
	if (!BeginWindow() || !scene->root)
	{
		ImGui::End();
		return;
	}
	rows.clear();
	Build(scene->root, -1, 0, -1);
	Toolbar();
	ImGui::Separator();
	GameObject* selected = scene->GetSelectedGO();
	std::string selection = selected ? selected->uuid : "";
	if (previous != selection && !startRename)
	{
		previous = selection;
		selectedFolder.clear();
		reveal = selection;
	}
	const bool filtering = !search.empty() || filter;
	for (int i = int(rows.size()) - 1; i >= 0; --i)
	{
		WindowHierarchy::Row& row = rows[i];
		if (filtering)
		{
			row.match = MatchesComponent(row) && (search.empty() || ImStristr(row.label.c_str(), nullptr, search.c_str(), nullptr));
			if (row.match)
				row.visible = true;
			if (row.visible && row.parent >= 0)
				rows[row.parent].visible = true;
		}
		if (row.key == reveal)
		{
			for (int j = row.parent; j >= 0; j = rows[j].parent)
			{
				if (tree->collapsed.erase(rows[j].key))
					save = true;
			}
		}
	}
	int current = 0;
	for (int i = 0; i < int(rows.size()); ++i)
	{
		WindowHierarchy::Row& row = rows[i];
		if (!filtering)
		{
			row.visible = i == 0 || (rows[row.parent].visible && !tree->collapsed.contains(rows[row.parent].key));
		}
		if (row.key == (selectedFolder.empty() ? selection : selectedFolder))
			current = i;
	}
	if (!rows[current].visible && !selectedFolder.empty())
		selectedFolder.clear();
	if (!rename.empty() &&
		std::ranges::none_of(rows, [&](WindowHierarchy::Row& row)
	{
		return row.visible && row.key == rename;
	}))
	{
		rename.clear();
		startRename = false;
	}
	const bool editable = !ScriptUI::Scene().Playing();
	if (ImGui::BeginChild("HierarchyRows"))
	{
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
		Marquee();
		for (int i = 0; i < int(rows.size()); ++i)
		{
			if (rows[i].visible)
				DrawRow(i);
		}
		ImGui::PopStyleVar();
		if (editable && ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && ImGui::IsMouseClicked(1))
		{
			context = scene->root->uuid;
			scene->UnselectGO();
			selectedFolder.clear();
		}
		if (editable && ImGui::BeginPopupContextWindow("HierarchyMenu", ImGuiPopupFlags_MouseButtonRight))
		{
			std::vector<WindowHierarchy::Row>::iterator target = std::ranges::find(rows, context, &Row::key);
			if (target != rows.end())
				Menu(*target);
			else
				ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
	}
	ImGui::EndChild();
	if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::GetIO().WantTextInput &&
		!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && !ImGui::IsMouseDown(1) && rename.empty())
	{
		if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A))
		{
			scene->UnselectGO();
			selectedFolder.clear();
			for (WindowHierarchy::Row& row : rows)
			{
				if (!row.depth || !row.folder.empty())
					continue;
				const bool select = filtering ? row.match : (row.visible || !editable);
				if (select)
					row.object->selected = true;
			}
		}
		else if (editable && rows[current].visible)
			Commands(rows[current], false);
	}
	FinishCommands();
	ImGui::End();
}
