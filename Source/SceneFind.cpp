#include "SceneFind.h"
#include "AudioEditor.h"
#include "ComponentScript.h"
#include "GameObject.h"
#include "Loggs.h"
#include "ModuleEditor.h"
#include "ModuleScene.h"
#include "PrefabEditor.h"
#include "SceneSettings.h"
#include "ScriptRuntime.h"
#include "WindowCodeEditor.h"
#include "WindowHierarchy.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include <algorithm>

namespace
{
	using Tree = EditorHierarchy;

	bool Inside(GameObject* node, GameObject* root)
	{
		for (; node; node = node->parent)
		{
			if (node == root)
				return true;
		}
		return false;
	}

	bool ProtectedRoot(GameObject* node)
	{
		return !node->parent || (ScriptUI::Scene().editingPrefab && !node->parent->parent);
	}

	int Descendants(GameObject* node)
	{
		int total = 0;
		for (GameObject* child : node->children)
			total += 1 + Descendants(child);
		return total;
	}

	void Icon(const char* key, ImVec2 pos, ImU32 tint)
	{
		const float size = ImGui::GetFontSize();
		if (ImTextureID image = ImGui::GetLabelIcon(key))
		{
			ImGui::GetWindowDrawList()->AddImage(image, pos, {pos.x + size, pos.y + size}, {0, 0}, {1, 1}, tint);
		}
	}

	std::string Path(GameObject* node)
	{
		std::string path;
		for (GameObject* parent = node->parent; parent; parent = parent->parent)
		{
			if (!path.empty())
				path = "  /  " + path;
			path = parent->name + path;
		}
		return path;
	}

	void Label(const std::string& text, ImVec2 pos, float right, ImU32 color)
	{
		if (right <= pos.x)
			return;
		ImDrawList* list = ImGui::GetWindowDrawList();
		ImVec2 end(right, pos.y + ImGui::GetFontSize() + 1);
		list->PushClipRect(pos, end, true);
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		ImGui::RenderTextEllipsis(list, pos, end, right, text.c_str(), text.c_str() + text.size(), nullptr);
		ImGui::PopStyleColor();
		list->PopClipRect();
	}

	void CommitName(GameObject* node, const std::string& draft)
	{
		if (!node || draft.find_first_not_of(" \t") == draft.npos || ScriptUI::Scene().Playing())
			return;
		if (!EditorProperties::Instance()->hierarchy.Locked(node))
			node->name = draft;
	}

	void ReleaseQuery()
	{
		ImGuiWindow* window = ImGui::FindWindowByName("##SceneFind");
		if (window && window->WasActive && ImGui::GetActiveID() == window->GetID("##Query"))
			ImGui::ClearActiveID();
	}

	bool Category(const char* name, int count, float width, bool selected)
	{
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const float height = ImGui::GetFrameHeight() + 3;
		const bool pressed = ImGui::InvisibleButton(name, {width, height});
		const bool hovered = ImGui::IsItemHovered();
		ImDrawList* list = ImGui::GetWindowDrawList();
		const ImVec2 end = ImGui::GetItemRectMax();
		const ImGuiCol_ background = selected ? ImGuiCol_HeaderActive : hovered ? ImGuiCol_HeaderHovered : ImGuiCol_FrameBg;
		list->AddRectFilled(pos, end, ImGui::GetColorU32(background), 4);
		const ImU32 tint = ImGui::GetColorU32(selected ? ImGuiCol_TextLink : ImGuiCol_Text);
		const float y = pos.y + (height - ImGui::GetFontSize()) * .5f;
		std::string number = std::to_string(count);
		float x = end.x - ImGui::CalcTextSize(number.c_str()).x - 7;
		Label(name, {pos.x + 7, y}, x - 3, tint);
		list->AddText({x, y}, ImGui::GetColorU32(ImGuiCol_Text, .72f), number.c_str());
		if (hovered)
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		return pressed;
	}
}

bool SceneFind::View::Filtered() const
{
	return !query.empty() || component || kind != Kind::Both;
}

bool SceneFind::IsOpen() const
{
	return open;
}

void SceneFind::Toggle()
{
	if (open)
		Close();
	else
		Open();
}

void SceneFind::Open()
{
	if (!open)
		ResetSearch();
	open = focus = true;
}

void SceneFind::Close()
{
	open = focus = holding = picking = browsing = false;
	focusRename = wantContext = scrollToCursor = false;
	view = {};
	history.clear();
	rename.clear();
	draggingOver.clear();
	anchor.clear();
	picked.clear();
}

void SceneFind::Reveal(GameObject* node)
{
	if (!node)
		return;
	// Find Usages can finish loading a different scene before its first draw.
	SceneProperties* scene = SceneProperties::Instance();
	if (sceneId != scene->root->uuid || generation != ScriptUI::Scene().generation)
	{
		Close();
		branches.clear();
		sceneId = scene->root->uuid;
		generation = ScriptUI::Scene().generation;
	}
	Open();
	ResetSearch();
	Navigate(node);
}

void SceneFind::Rename(GameObject* node)
{
	if (!node || ScriptUI::Scene().Playing() || EditorProperties::Instance()->hierarchy.Locked(node))
		return;
	Open();
	if (!node->selected && node->parent)
		Navigate(node);
	StartRename(node);
}

void SceneFind::StartRename(GameObject* node)
{
	rename = node->uuid;
	draft = node->name;
	view.cursor = rename;
	focusRename = scrollToCursor = true;
	focus = false;
}

void SceneFind::EditName(GameObject* node)
{
	ImGui::SetNextItemWidth(-1);
	if (focusRename)
		ImGui::SetKeyboardFocusHere();
	const bool enter = ImGui::InputText("##Rename", &draft, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		rename.clear();
	else if (enter || (!focusRename && ImGui::IsItemDeactivated()))
	{
		CommitName(node, draft);
		rename.clear();
	}
	focusRename = false;
}

bool SceneFind::StaysOnLevel() const
{
	if (picked.empty())
		return false;
	const std::vector<GameObject*> selection = Tree::Selection();
	return selection.size() == 1 && selection.front()->uuid == picked;
}

GameObject* SceneFind::Scope()
{
	SceneProperties* scene = SceneProperties::Instance();
	if (EditorProperties::Instance()->referencePick.Active())
		return scene->root;
	if (open && !view.root.empty() && (holding || StaysOnLevel() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)))
	{
		if (GameObject* root = Scripts::Find(scene->root, view.root))
			return root;
	}
	GameObject* common = nullptr;
	for (GameObject* node : Tree::Selection())
	{
		if (!common)
			common = node;
		while (common && !Inside(node, common))
			common = common->parent;
		if (common == scene->root)
			break;
	}
	return common ? common : scene->root;
}

void SceneFind::Navigate(GameObject* node)
{
	if (!node || picking)
		return;
	SceneProperties* scene = SceneProperties::Instance();
	if (node->parent)
		scene->Select(node, false);
	else
		scene->UnselectGO();
	anchor = node->uuid;
	picked.clear();
	holding = false;
}

void SceneFind::Back(GameObject* root)
{
	SceneProperties* scene = SceneProperties::Instance();
	for (std::reverse_iterator<std::vector<SceneFind::View>::iterator> it = history.rbegin(); it != history.rend(); ++it)
	{
		GameObject* previous = Scripts::Find(scene->root, it->root);
		if (previous && Inside(root, previous))
		{
			Navigate(previous);
			return;
		}
	}
	Navigate(root->parent);
}

void SceneFind::ResetSearch()
{
	view.query.clear();
	view.kind = Kind::Both;
	view.component = 0;
	view.type.clear();
	view.cursor.clear();
	view.scroll = 0;
	restoreScroll = true;
	browsing = false;
}

bool SceneFind::Breadcrumb(const ImRect& available, bool input)
{
	GameObject* root = Scope();
	if (!root)
		return false;
	const float font = ImGui::GetFontSize();
	const float gap = font + 1;
	const float height = available.GetHeight();
	const float cap = available.GetWidth();
	std::vector<GameObject*> path;
	for (GameObject* node = root; node; node = node->parent)
		path.push_back(node);
	std::ranges::reverse(path);

	// Fit the active node first, then its nearest parents. The scene icon always goes home.
	auto width = [&](GameObject* node)
	{
		float size = font + 15 + ImGui::CalcTextSize(node->name.c_str()).x;
		if (node == root)
		{
			size += font + 4;
			if (!root->children.empty())
				size += 6 + ImGui::CalcTextSize(std::to_string(root->children.size()).c_str()).x;
		}
		return size;
	};
	const int last = int(path.size()) - 1;
	const float home = font + 12;
	float used = width(root);
	int first = last;
	while (first > 0 && used + gap + width(path[first - 1]) <= cap)
		used += gap + width(path[--first]);
	if (first)
	{
		while (first < last && used + home + gap + (first > 1 ? 2 * gap : 0) > cap)
		{
			used -= width(path[first++]) + gap;
		}
		used += home + gap + (first > 1 ? 2 * gap : 0);
	}
	used = ImMin(used, cap);
	const float x = available.GetCenter().x - used * .5f;
	const float top = available.Min.y;
	bounds = {{x, top}, {x + used, top + height}};
	ImGui::SetCursorScreenPos(bounds.Min);
	int flags =
		ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground;
	if (!input)
		flags |= ImGuiWindowFlags_NoInputs;
	if (ImGui::BeginChild("ScenePath", bounds.GetSize(), 0, flags))
	{
		ImDrawList* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(bounds.Min, bounds.Max, ImGui::GetColorU32(ImGuiCol_WindowBg, .96f), height * .5f);
		list->AddRect(bounds.Min, bounds.Max, ImGui::GetColorU32(ImGuiCol_Text, .18f), height * .5f);
		float left = x + 2;
		const float y = top + (height - font) * .5f;
		const float center = top + height * .5f;
		const ImU32 muted = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		for (int i = 0; i <= last; ++i)
		{
			if (i && i < first)
			{
				if (i != 1)
					continue;
				ImGui::SetCursorScreenPos({left, top + 2});
				if (ImGui::InvisibleButton("Ancestors", {2 * gap, height - 4}))
					ImGui::OpenPopup("Levels");
				list->AddText({left + 3, y}, muted, "...");
				if (ImGui::BeginPopup("Levels"))
				{
					for (int j = 1; j < first; ++j)
					{
						ImGui::PushID(path[j]->uuid.c_str());
						if (ImGui::MenuItem(path[j]->name.c_str()))
							Navigate(path[j]);
						Drop(path[j], false, false);
						ImGui::PopID();
					}
					ImGui::EndPopup();
				}
				left += 2 * gap;
				continue;
			}
			GameObject* node = path[i];
			const bool current = i == last;
			const bool shortName = !i && first;
			const float right = current ? bounds.Max.x - 2 : left + (shortName ? home : width(node));
			ImGui::SetCursorScreenPos({left, top + 2});
			const bool click = ImGui::InvisibleButton(node->uuid.c_str(), {ImMax(1.f, right - left), height - 4});
			const bool hovered = ImGui::IsItemHovered();
			if (hovered || (current && (open || node->parent)))
			{
				list->AddRectFilled({left, top + 2}, {right, bounds.Max.y - 2},
					ImGui::GetColorU32(current ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered), height * .46f);
			}
			ImU32 tint = ImGui::GetColorU32(current && (open || node->parent) ? ImGuiCol_TextLink : ImGuiCol_Text);
			Icon(SceneSettings::ObjectIcon(node), {left + 5, y}, tint);
			float end = right - 4;
			if (current)
			{
				end -= font;
				ImGui::RenderArrow(list, {end, center - font * .35f}, tint, open ? ImGuiDir_Up : ImGuiDir_Down, .7f);
				if (!node->children.empty() && end - left > font * 4)
				{
					std::string count = std::to_string(node->children.size());
					end -= ImGui::CalcTextSize(count.c_str()).x;
					list->AddText({end, y}, ImGui::GetColorU32(ImGuiCol_Text, .7f), count.c_str());
					end -= 5;
				}
			}
			else
				ImGui::RenderArrow(list, {right + 1, center - font * .33f}, muted, ImGuiDir_Right, .65f);
			if (!shortName)
				Label(node->name, {left + font + 9, y}, end, tint);
			if (hovered)
			{
				ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
				if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
					ImGui::SetTooltip("%s\n%zu children, %d descendants", node->name.c_str(), node->children.size(), Descendants(node));
			}
			Drop(node, false, false);
			if (click && !ImGui::IsMouseDragPastThreshold(0))
			{
				if (current)
					Toggle();
				else
					Navigate(node);
			}
			left = right + gap;
		}
	}
	ImGui::EndChild();
	return ImGui::IsMouseHoveringRect(bounds.Min, bounds.Max);
}

bool SceneFind::Expanded(const Row& row) const
{
	if (view.Filtered())
		return true;
	std::map<std::string, SceneFind::Branch>::const_iterator it = branches.find(view.root);
	if (it == branches.end())
		return !row.depth;
	if (!row.depth)
		return !it->second.collapsed;
	return it->second.expanded.contains(row.node->uuid);
}

void SceneFind::Expand(const Row& row, bool expand)
{
	SceneFind::Branch& branch = branches[view.root];
	if (!row.depth)
		branch.collapsed = !expand;
	else if (expand)
		branch.expanded.insert(row.node->uuid);
	else
		branch.expanded.erase(row.node->uuid);
}

void SceneFind::Build(GameObject* root)
{
	rows.clear();
	spatial = nonSpatial = 0;
	const bool filtering = view.Filtered();
	auto visit = [&](auto& self, GameObject* node, int depth, bool show) -> bool
	{
		bool spatialNode = node->GetComponent(TRANSFORM) != nullptr;
		const bool candidate = depth && (view.query.empty() || ImStristr(node->name.c_str(), nullptr, view.query.c_str(), nullptr)) &&
			WindowHierarchy::MatchesComponent(node, view.component, view.type);
		if (candidate)
		{
			if (spatialNode)
				++spatial;
			else
				++nonSpatial;
		}
		const bool matches = candidate && (view.kind == Kind::Both || spatialNode == (view.kind == Kind::Spatial));
		const int index = int(rows.size());
		rows.push_back({node, depth, matches, !depth || (filtering ? matches : show)});
		const bool children = show && Expanded(rows[index]);
		for (GameObject* child : node->children)
		{
			if (self(self, child, depth + 1, children) && filtering)
				rows[index].shown = true;
		}
		return rows[index].shown;
	};
	visit(visit, root, 0, true);

	// Append a compact entry for each selection absent from the visible tree.
	// Context ancestors already have a row and must not be duplicated.
	std::vector<GameObject*> extra;
	for (const SceneFind::Row& row : rows)
	{
		if (!row.shown && row.node->selected && !picking)
			extra.push_back(row.node);
	}
	std::erase_if(rows, [](const Row& row)
	{
		return !row.shown;
	});
	for (GameObject* node : extra)
		rows.push_back({node, 1, false, true, true});
	if (!rename.empty() &&
		std::ranges::none_of(rows, [&](const Row& row)
	{
		return row.node->uuid == rename;
	}))
		rename.clear();
	if (view.cursor.empty() ||
		std::ranges::none_of(rows, [&](const Row& row)
	{
		return row.node->uuid == view.cursor;
	}))
	{
		Inspector::ReferencePick& picker = EditorProperties::Instance()->referencePick;
		std::vector<SceneFind::Row>::iterator match = std::ranges::find_if(rows, [&](const Row& row)
		{
			return row.matches && (!picking || picker.Compatible(*row.node));
		});
		view.cursor = match == rows.end() ? root->uuid : match->node->uuid;
	}
}

void SceneFind::Search(GameObject* root)
{
	ImGuiStyle& style = ImGui::GetStyle();
	const float font = ImGui::GetFontSize();
	const float button = ImGui::GetFrameHeight();
	const float gap = style.ItemSpacing.x;
	if (root->parent && !picking)
	{
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		if (ImGui::InvisibleButton("Back", {button, button}))
			Back(root);
		ImGui::RenderArrow(ImGui::GetWindowDrawList(), {pos.x + (button - font) * .5f, pos.y + (button - font) * .5f},
			ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_TextLink : ImGuiCol_Text), ImGuiDir_Left);
		ImGui::SetItemTooltip("Back (Backspace)");
		ImGui::SameLine();
	}
	const bool clear = view.Filtered();
	const float width = ImGui::GetContentRegionAvail().x - (button + gap + 3) * (clear ? 2 : 1);
	std::string hint = picking ? "Find a reference..." : "Find inside " + root->name + "...";
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::SetNextItemWidth(ImMax(20.f, width));
	if (focus && rename.empty())
	{
		ImGui::SetKeyboardFocusHere();
		focus = false;
	}
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {font + 9, style.FramePadding.y});
	const bool changed = ImGui::InputTextWithHint("##Query", hint.c_str(), &view.query);
	ImGui::PopStyleVar();
	Icon("Hierarchy.search", {pos.x + 5, pos.y + style.FramePadding.y}, ImGui::GetColorU32(ImGuiCol_TextDisabled));
	if (changed)
	{
		browsing = false;
		view.cursor.clear();
		restoreScroll = true;
		view.scroll = 0;
	}
	if (clear)
	{
		ImGui::SameLine();
		if (ImGui::Button("x##Clear", {button, button}))
		{
			ResetSearch();
			focus = true;
		}
		ImGui::SetItemTooltip("Clear search and filters");
	}
	ImGui::SameLine();
	if (ImGui::ToggleButton("Filter", view.component != 0, ImGui::GetLabelIcon("Hierarchy.filter"), style.FramePadding.y))
		ImGui::OpenPopup("Component filter");
	ImGui::SetItemTooltip("Filter by component or script");
	ImGui::SetNextWindowSizeConstraints({18 * font, 0}, {32 * font, 22 * font});
	if (ImGui::BeginPopup("Component filter"))
	{
		const int component = view.component;
		const std::string type = view.type;
		WindowHierarchy::ComponentFilter(root, view.component, view.type, filterQuery);
		if (view.component != component || view.type != type)
		{
			view.cursor.clear();
			view.scroll = 0;
			restoreScroll = true;
		}
		ImGui::EndPopup();
	}
	if (view.component)
	{
		const std::string label = view.type.empty() ? ComponentTypeToString(static_cast<CO_TYPE>(view.component)) : view.type;
		if (ImGui::SmallButton((label + "  x##ClearType").c_str()))
		{
			view.component = 0;
			view.type.clear();
			view.cursor.clear();
		}
	}
	const float half = ImMax(1.f, (ImGui::GetContentRegionAvail().x - gap) * .5f);
	Kind pressed = Kind::Both;
	if (Category("Spatial", spatial, half, view.kind == Kind::Spatial))
		pressed = Kind::Spatial;
	ImGui::SameLine();
	if (Category("Non-spatial", nonSpatial, half, view.kind == Kind::NonSpatial))
		pressed = Kind::NonSpatial;
	if (pressed != Kind::Both)
	{
		view.kind = view.kind == pressed ? Kind::Both : pressed;
		view.cursor.clear();
		view.scroll = 0;
		restoreScroll = true;
	}
}

void SceneFind::Select(int index, bool context, bool enter)
{
	const SceneFind::Row& row = rows[index];
	GameObject* node = row.node;
	SceneProperties* scene = SceneProperties::Instance();
	ImGuiIO& io = ImGui::GetIO();
	if (picking)
	{
		if (!context)
			EditorProperties::Instance()->referencePick.Choose(node);
		return;
	}
	view.cursor = node->uuid;
	browsing = true;
	if (context)
	{
		if (!node->parent)
			scene->UnselectGO();
		else if (node->selected)
			scene->SetSelected(node, true);
		else
			scene->Select(node, false);
		picked = node->uuid;
		holding = true;
		return;
	}
	if (!node->parent || enter)
	{
		Navigate(node);
		return;
	}
	if (!io.KeyShift && !io.KeyCtrl)
	{
		scene->Select(node, false);
		anchor = picked = node->uuid;
		return;
	}
	const bool starting = !holding;
	holding = true;
	std::vector<SceneFind::Row>::iterator first = std::ranges::find_if(rows, [&](const Row& item)
	{
		return item.matches && item.node->uuid == anchor;
	});
	if (io.KeyShift && first != rows.end() && row.matches)
	{
		if (!io.KeyCtrl)
			scene->UnselectGO();
		const int other = int(first - rows.begin());
		for (int i = ImMin(other, index); i <= ImMax(other, index); ++i)
		{
			if (rows[i].matches)
				scene->SetSelected(rows[i].node, true);
		}
		scene->SetSelected(node, true);
	}
	else
	{
		// The initial Ctrl-click starts a group of siblings, without dragging their parent into it.
		if (starting && index && rows.front().node->selected && Tree::Selection().size() == 1)
			scene->UnselectGO();
		scene->Select(node, io.KeyCtrl);
		anchor = node->uuid;
	}
	const std::vector<GameObject*> selection = Tree::Selection();
	if (selection.size() == 1)
		picked = selection.front()->uuid;
}

void SceneFind::Drop(GameObject* target, bool insert, bool collapsed)
{
	if (picking || ScriptUI::Scene().Playing() || !ImGui::GetDragDropPayload() || !ImGui::BeginDragDropTarget())
		return;
	const ImGuiPayload* payload = ImGui::GetDragDropPayload();
	EditorHierarchy& tree = EditorProperties::Instance()->hierarchy;
	if (payload->IsDataType("Nodes"))
	{
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();
		const float part = (ImGui::GetMousePos().y - min.y) / (max.y - min.y);
		const bool edge = insert && (part < .25f || part > .75f);
		GameObject* parent = edge ? target->parent : target;
		if (!edge && collapsed)
		{
			if (draggingOver != target->uuid || dragFrame != ImGui::GetFrameCount() - 1)
			{
				draggingOver = target->uuid;
				dragTime = ImGui::GetTime();
			}
			else if (ImGui::GetTime() - dragTime >= .45)
			{
				if (target->uuid == view.root)
					branches[view.root].collapsed = false;
				else
					branches[view.root].expanded.insert(target->uuid);
			}
			dragFrame = ImGui::GetFrameCount();
		}
		const ImU32 color = ImGui::GetColorU32(ImGuiCol_TextLink);
		const float y = part < .25f ? min.y : max.y;
		ImDrawList* list = ImGui::GetWindowDrawList();
		if (edge)
			list->AddLine({min.x, y}, {max.x, y}, color, 2);
		else
			list->AddRect(min, max, color);
		const ImGuiPayload* delivered = ImGui::AcceptDragDropPayload("Nodes", ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
		if (delivered && parent)
		{
			GameObject* source = Scripts::Find(SceneProperties::Instance()->root, static_cast<const char*>(delivered->Data));
			if (source)
			{
				std::vector<GameObject*> moving = source->selected ? Tree::Selection(true) : std::vector<GameObject*>{source};
				GameObject* before = nullptr;
				if (edge)
				{
					std::vector<GameObject*>& siblings = parent->children;
					std::vector<GameObject*>::iterator at = std::ranges::find(siblings, target);
					if (part > .75f && at != siblings.end())
						++at;
					while (at != siblings.end() && std::ranges::contains(moving, *at))
						++at;
					if (at != siblings.end())
						before = *at;
				}
				if ((ScriptUI::Scene().editingPrefab && !parent->parent) || std::ranges::any_of(moving, ProtectedRoot) ||
					!Tree::Move(moving, parent, {}, before, true))
				{
					LOG(LOG_TYPE::ATTENTION, "Cannot move this selection. Check locks, cycles and parent transforms.");
				}
			}
		}
	}
	else if (payload->IsDataType("ContentBrowserItem") && !tree.Locked(target) && !(ScriptUI::Scene().editingPrefab && !target->parent))
	{
		if (const ImGuiPayload* asset = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
		{
			const char* path = static_cast<const char*>(asset->Data);
			AudioEditor::Drop(target, path);
			PrefabEditor::Drop(path, target, {});
		}
	}
	ImGui::EndDragDropTarget();
}

void SceneFind::Drag(const Row& row)
{
	GameObject* node = row.node;
	if (!ProtectedRoot(node) && !EditorProperties::Instance()->hierarchy.Locked(node) && ImGui::BeginDragDropSource())
	{
		ImGui::SetDragDropPayload("Nodes", node->uuid.c_str(), node->uuid.size() + 1);
		ImGui::TextUnformatted(node->name.c_str());
		ImGui::EndDragDropSource();
	}
	Drop(node, row.depth && !row.extra && !view.Filtered(), !Expanded(row) && !node->children.empty());
}

void SceneFind::DrawRow(int index, SceneSettings& settings)
{
	const SceneFind::Row& row = rows[index];
	GameObject* node = row.node;
	EditorProperties& properties = *EditorProperties::Instance();
	EditorHierarchy& tree = properties.hierarchy;
	const bool hidden = tree.Hidden(node);
	const bool locked = tree.Locked(node);
	const bool eligible = !picking || properties.referencePick.Compatible(*node);
	const bool editable = !picking && !ScriptUI::Scene().Playing();
	const float font = ImGui::GetFontSize();
	const float height = ImGui::GetFrameHeight() + 2;
	const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	const float y = pos.y + (height - font) * .5f;
	const float indent = ImGui::HierarchyIndent();
	const int depth = row.extra ? 0 : ImMin(row.depth, int(width / (indent * 2.5f)));
	const float left = pos.x + indent * depth;
	const float x = left + indent;
	const bool branch = !row.extra && !node->children.empty();
	const bool expandable = branch && !view.Filtered();
	const ImVec2 mouse = ImGui::GetMousePos();
	const bool clicked = ImGui::InvisibleButton("Row", {width, height});
	const bool hover = ImGui::IsItemHovered();
	bool rightClick = ImGui::IsItemClicked(ImGuiMouseButton_Right);
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImVec2 end = ImGui::GetItemRectMax();
	if (row.extra)
	{
		list->AddRectFilled(pos, end, IM_COL32(240, 165, 70, hover ? 54 : 26), 3);
		if (!rows[index - 1].extra)
			list->AddLine(pos, {end.x, pos.y}, IM_COL32(245, 184, 116, 95));
	}
	else if (node->selected || hover)
	{
		list->AddRectFilled(pos, end, ImGui::GetColorU32(node->selected ? ImGuiCol_HeaderActive : ImGuiCol_HeaderHovered), 3);
	}
	if (view.cursor == node->uuid && (browsing || view.Filtered()))
		list->AddRect(pos, end, ImGui::GetColorU32(ImGuiCol_TextLink, .65f), 3);
	if (hover && node->parent && eligible)
		settings.findHover = node->uuid;
	const bool faded = hidden || !eligible || !node->active || (view.Filtered() && !row.matches && !row.extra);
	const ImU32 tint = faded ? ImGui::GetColorU32(ImGuiCol_TextDisabled)
		: row.extra			 ? IM_COL32(241, 183, 118, 255)
							 : ImGui::GetColorU32(ImGuiCol_Text);
	if (depth)
		ImGui::DrawHierarchyGuides(pos, depth);
	if (expandable)
		ImGui::DrawHierarchyArrow({left, pos.y + 1}, tint, Expanded(row));
	Icon(SceneSettings::ObjectIcon(node), {x + 1, y}, tint);
	float right = end.x - 4;
	bool acted = false;
	if (editable && node->parent && (hover || hidden || locked))
	{
		auto toggle = [&](Tree::Keys& keys, bool enabled, const char* icon, const char* tip)
		{
			right -= height;
			const bool over = hover && mouse.x >= right && mouse.x < right + height;
			const bool inherited = tree.Inherited(node->parent, Tree::Folder(node), keys);
			Icon(icon, {right + (height - font) * .5f, y},
				ImGui::GetColorU32(over ? ImGuiCol_TextLink : ImGuiCol_Text, inherited ? .42f : .85f));
			if (!over)
				return;
			acted = true;
			ImGui::SetTooltip("%s", inherited ? "Inherited from a parent or Hierarchy folder" : tip);
			if (clicked && !inherited)
			{
				if (enabled)
					keys.erase(node->uuid);
				else
					keys.insert(node->uuid);
				tree.Save();
			}
		};
		toggle(tree.locked, locked, locked ? "Hierarchy.lock" : "Hierarchy.lock-open", locked ? "Unlock" : "Lock");
		toggle(tree.hidden, hidden, hidden ? "Hierarchy.eye-off" : "Hierarchy.eye", hidden ? "Show in Scene" : "Hide in Scene");
	}
	const float nameX = x + font + 5;
	if (branch)
	{
		std::string count = std::to_string(node->children.size());
		right -= ImGui::CalcTextSize(count.c_str()).x;
		list->AddText({right, y}, ImGui::GetColorU32(ImGuiCol_TextDisabled), count.c_str());
		right -= 6;
	}
	const float nameWidth = ImGui::CalcTextSize(node->name.c_str()).x;
	std::string detail;
	if (row.extra)
	{
		detail = Path(node);
		const float space = right - nameX - ImMin(nameWidth + 8, (right - nameX) * .56f);
		if (ImGui::CalcTextSize(detail.c_str()).x > space && node->parent)
			detail = "... / " + node->parent->name;
	}
	else if (!node->GetComponent(TRANSFORM))
	{
		if (ComponentScript* scripts = node->GetComponent<ComponentScript>(SCRIPT); scripts && !scripts->entries.empty())
		{
			detail = "C# " + scripts->entries.front().className;
			if (scripts->entries.size() > 1)
				detail += " +" + std::to_string(scripts->entries.size() - 1);
		}
	}
	if (!detail.empty())
	{
		const float space = right - nameX;
		const float detailWidth = ImGui::CalcTextSize(detail.c_str()).x;
		const float at = ImMax(nameX + ImMin(nameWidth + 8, space * .56f), right - detailWidth);
		if (row.extra || at + detailWidth <= right + .5f)
		{
			Label(detail, {at, y}, right, ImGui::GetColorU32(ImGuiCol_Text, .49f));
			right = at - 5;
		}
	}
	Label(node->name, {nameX, y}, right, tint);
	if (hover && !acted)
	{
		if (!eligible)
			ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
		{
			std::string path = Path(node);
			ImGui::SetTooltip(
				"%s%s%s%s", path.c_str(), path.empty() ? "" : "  /  ", node->name.c_str(), eligible ? "" : "\nIncompatible target");
		}
	}
	if (editable)
		Drag(row);
	if (rightClick && !picking)
	{
		Select(index, true, false);
		wantContext = true;
	}
	if (clicked && !acted && !ImGui::IsMouseDragPastThreshold(0))
	{
		if (expandable && mouse.x < x)
			Expand(row, !Expanded(row));
		else if (eligible)
		{
			// The first click must have picked this row, so two quick clicks on different rows never enter one.
			const bool modified = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;
			const bool enter = !modified && ImGui::GetIO().MouseClickedLastCount[0] == 2 && picked == node->uuid;
			Select(index, false, enter);
		}
	}
}

void SceneFind::Keys(ModuleEditor& editor)
{
	ImGuiIO& io = ImGui::GetIO();
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F) ||
		(!io.WantTextInput && (ImGui::IsKeyChordPressed(ImGuiKey_Slash) || ImGui::IsKeyChordPressed(ImGuiKey_GraveAccent))))
	{
		focus = true;
		return;
	}
	std::vector<SceneFind::Row>::iterator current = std::ranges::find_if(rows, [&](const Row& row)
	{
		return row.node->uuid == view.cursor;
	});
	if (current == rows.end())
		return;
	const bool up = ImGui::IsKeyPressed(ImGuiKey_UpArrow);
	const bool down = ImGui::IsKeyPressed(ImGuiKey_DownArrow);
	if (up || down)
	{
		ReleaseQuery();
		int i = int(current - rows.begin());
		for (size_t step = 0; step < rows.size(); ++step)
		{
			i = (i + (down ? 1 : -1) + int(rows.size())) % int(rows.size());
			if (view.Filtered() && !rows[i].matches && !rows[i].extra)
				continue;
			if (picking && !EditorProperties::Instance()->referencePick.Compatible(*rows[i].node))
				continue;
			view.cursor = rows[i].node->uuid;
			scrollToCursor = browsing = true;
			break;
		}
		return;
	}
	if (entering)
	{
		Inspector::ReferencePick& picker = EditorProperties::Instance()->referencePick;
		if (picker.Multiple())
			picker.Finish();
		else if (!view.Filtered() || current->matches || current->extra)
			Select(int(current - rows.begin()), false, !io.KeyCtrl && !io.KeyShift);
		return;
	}
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_2) && !picking)
	{
		GameObject* selected = SceneProperties::Instance()->GetSelectedGO();
		if (browsing || view.Filtered())
			selected = current->node;
		if (selected && selected->parent)
			Rename(selected);
		return;
	}
	if (io.WantTextInput && !(view.query.empty() && (ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_LeftArrow))))
		return;
	if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_RightArrow))
	{
		// Filtered paths are expanded automatically. Keep the unfiltered branch state intact.
		if (view.Filtered())
			return;
		const bool expand = ImGui::IsKeyPressed(ImGuiKey_RightArrow);
		if (!expand && (!Expanded(*current) || current->node->children.empty()) && current->depth)
		{
			view.cursor = current->node->parent->uuid;
			scrollToCursor = true;
		}
		else
			Expand(*current, expand);
		browsing = true;
		return;
	}
	if (picking)
		return;
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A))
	{
		SceneProperties* scene = SceneProperties::Instance();
		scene->UnselectGO();
		for (const SceneFind::Row& row : rows)
		{
			if (row.matches)
				scene->SetSelected(row.node, true);
		}
	}
	else if (ImGui::IsKeyChordPressed(ImGuiKey_F))
		EditorProperties::Instance()->referencePick.locate = current->node->uuid;
	else if (io.KeyCtrl || ImGui::IsKeyPressed(ImGuiKey_Delete, false))
		editor.Hierarchy().SceneActions(editor, false);
}

void SceneFind::DrawRows(SceneSettings& settings)
{
	const float height = ImGui::GetFrameHeight() + 2;
	if (restoreScroll)
		ImGui::SetNextWindowScroll({-1, view.scroll});
	if (ImGui::BeginChild("FindRows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs))
	{
		if (!restoreScroll)
			view.scroll = ImGui::GetScrollY();
		restoreScroll = false;
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
		ImGuiListClipper clipper;
		clipper.Begin(int(rows.size()), height);
		if (scrollToCursor || !rename.empty())
		{
			std::vector<SceneFind::Row>::iterator target = std::ranges::find_if(rows, [&](const Row& row)
			{
				return row.node->uuid == (rename.empty() ? view.cursor : rename);
			});
			if (target != rows.end())
				clipper.IncludeItemByIndex(int(target - rows.begin()));
		}
		while (clipper.Step())
		{
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
			{
				SceneFind::Row& row = rows[i];
				GameObject* node = row.node;
				ImGui::PushID(node->uuid.c_str());
				if (scrollToCursor && node->uuid == view.cursor)
				{
					ImGui::SetScrollFromPosY(ImGui::GetCursorPosY() + height * .5f);
					scrollToCursor = false;
				}
				if (node->uuid == rename)
				{
					ImGui::PushStyleVar(
						ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, ImGui::GetStyle().FramePadding.y + 1));
					EditName(node);
					ImGui::PopStyleVar();
				}
				else
					DrawRow(i, settings);
				ImGui::PopID();
			}
		}
		if (rows.size() == 1 && view.Filtered())
			ImGui::TextDisabled("No matching nodes");
		ImGui::PopStyleVar();
	}
	ImGui::EndChild();
}

bool SceneFind::Draw(ModuleEditor& editor, SceneSettings& settings, bool input)
{
	settings.findHover.clear();
	SceneProperties* scene = SceneProperties::Instance();
	ModuleScene& document = ScriptUI::Scene();
	if (!scene->root || scene->loadSceneRequest)
	{
		Close();
		return false;
	}
	if (sceneId != scene->root->uuid || generation != document.generation)
	{
		if (!sceneId.empty())
			Close();
		branches.clear();
		generation = document.generation;
		sceneId = scene->root->uuid;
	}
	if (!open)
		return false;
	const ImGuiIO& io = ImGui::GetIO();
	if (!io.KeyCtrl && !io.KeyShift && !ImGui::IsAnyMouseDown())
		holding = false;
	if (!picked.empty() && !StaysOnLevel())
	{
		// Deleting the picked node keeps its level open. Any other change follows the new selection.
		const bool deleted = !scene->GetSelectedGO() && !Scripts::Find(scene->root, picked);
		picked.clear();
		if (deleted)
			Navigate(Scripts::Find(scene->root, view.root));
	}
	if (!ImGui::GetDragDropPayload())
		draggingOver.clear();
	const bool menu = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
	if (input && !menu && ImGui::IsWindowHovered() && !bounds.Contains(io.MousePos) && (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1)) &&
		!ImGui::GetDragDropPayload())
	{
		if (!rename.empty())
			CommitName(Scripts::Find(scene->root, rename), draft);
		Close();
		return false;
	}
	Inspector::ReferencePick& picker = EditorProperties::Instance()->referencePick;
	if (picking != picker.Active())
	{
		ReleaseQuery();
		picking = picker.Active();
		if (picking)
		{
			beforePick = view;
			view = {};
			rename.clear();
		}
		else
			view = beforePick;
		restoreScroll = focus = true;
	}
	GameObject* root = Scope();
	if (view.root != root->uuid)
	{
		// Restore a visited ancestor, otherwise start the new branch with its immediate children.
		std::vector<SceneFind::View>::iterator previous = std::ranges::find(history, root->uuid, &View::root);
		if (!picking && previous != history.end())
		{
			view = *previous;
			history.erase(previous, history.end());
		}
		else
		{
			if (!view.root.empty() && !picking)
			{
				GameObject* old = Scripts::Find(scene->root, view.root);
				if (old && Inside(root, old))
					history.push_back(view);
				else
					history.clear();
			}
			view = {};
			view.root = root->uuid;
		}
		ReleaseQuery();
		if (!rename.empty())
			view.cursor = rename;
		restoreScroll = true;
		browsing = false;
	}
	const std::string parentId = root->parent ? root->parent->uuid : "";
	Build(root);
	const ImGuiStyle& style = ImGui::GetStyle();
	const float font = ImGui::GetFontSize();
	const float top = bounds.Max.y + 5;
	const ImGuiViewportP* viewport = ImGui::GetCurrentWindow()->Viewport;
	ImRect area = viewport->GetWorkRect();
	area.ClipWith(ImGui::GetCurrentWindow()->Rect());
	const float width = ImMin(26 * font, ImMax(1.f, area.GetWidth() - 12));
	const float height = ImGui::GetFrameHeight() + 2;
	const float maxHeight = ImMin(area.GetHeight() * .4f, area.Max.y - top - 4);
	const float controls =
		2 * style.WindowPadding.y + 3 * style.ItemSpacing.y + 2 * height + 3 + (view.component ? ImGui::GetTextLineHeightWithSpacing() : 0);
	const int count = int(rows.size()) + (view.Filtered() && rows.size() == 1 ? 1 : 0);
	const float panel = ImMin(ImMax(1.f, maxHeight), controls + height * ImMax(2, count));
	const float x = ImClamp(bounds.GetCenter().x - width * .5f, area.Min.x + 5, area.Max.x - width - 5);
	ImGui::SetNextWindowViewport(viewport->ID);
	ImGui::SetNextWindowPos({x, top});
	ImGui::SetNextWindowSize({width, panel});
	if ((focus || focusRename) && input)
		ImGui::SetNextWindowFocus();
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavInputs;
	if (!input)
		flags |= ImGuiWindowFlags_NoInputs;
	const bool visible = ImGui::Begin("##SceneFind", nullptr, flags);
	const bool focused = input && !menu && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
	bool close = false;
	if (visible)
	{
		const bool renaming = !rename.empty();
		const bool escape = focused && !renaming && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
		const bool back = focused && !renaming && view.query.empty() && ImGui::IsKeyPressed(ImGuiKey_Backspace, false);
		entering = focused && !renaming && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
		const bool filtered = view.Filtered();
		const bool wantFocus = focus;
		const SceneFind::View old = view;
		Search(root);
		if (!input)
			focus = wantFocus;
		if (escape)
		{
			if (picking)
				picker.Cancel();
			else if (filtered)
			{
				ResetSearch();
				ImGui::ClearActiveID();
				focus = true;
			}
			else
				close = true;
		}
		if (back && !picking)
			Back(root);
		if (old.query != view.query || old.component != view.component || old.type != view.type || old.kind != view.kind)
			Build(root);
		ImGui::Separator();
		DrawRows(settings);
		if (wantContext)
		{
			wantContext = false;
			ImGui::OpenPopup("Node actions");
		}
		if (ImGui::BeginPopup("Node actions"))
		{
			editor.Hierarchy().SceneActions(editor, true);
			ImGui::EndPopup();
		}
		else if (focused && !renaming && !escape && !back && !ImGui::GetDragDropPayload() &&
			!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
			Keys(editor);
	}
	ImGui::End();
	rows.clear();
	if (!parentId.empty() && !Scripts::Find(scene->root, view.root) && !scene->GetSelectedGO())
	{
		if (GameObject* parent = Scripts::Find(scene->root, parentId))
			Navigate(parent);
	}
	if (close)
	{
		Close();
		ImGui::SetWindowFocus("Scene Editor");
	}
	return hovered || focused || menu;
}
