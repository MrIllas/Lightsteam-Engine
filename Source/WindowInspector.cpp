#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowInspector.h"
#include "InspectorComponents.h"
#include "InspectorPlay.h"
#include "EditorWorkspace.h"
#include "WindowLibrary.h"
#include "WindowScene.h"
#include "WindowCodeEditor.h"
#include "GameObject.h"
#include "ModuleEditor.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ResourceMesh.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>

namespace
{
	ImVec2 InitialSize(ImVec2 viewport, float scale)
	{
		const float height = ImMin(viewport.y, viewport.x * 9.f / 16.f) / scale;
		ImVec2 size;
		if (height <= 1440)
		{
			size = ImLerp(ImVec2(320, 460), ImVec2(360, 540), ImSaturate((height - 720) / 720));
		}
		else
		{
			size = ImLerp(ImVec2(360, 540), ImVec2(380, 570), ImSaturate((height - 1440) / 720));
		}
		return ImTrunc(size * scale);
	}

	ImVec2 InitialPosition(const ImRect& area, ImVec2 size, ImRect selection)
	{
		size = ImMin(size, area.GetSize());
		const float middle = area.GetCenter().y - size.y * .5f;
		ImVec2 best(area.Min.x, middle);
		if (selection.IsInverted())
			return best;

		// Prefer a clear spot on the left. If neither side fits, cover as little of the selection as possible.
		selection.Expand(ImGui::GetFontSize());
		float minimum = FLT_MAX;
		for (float x : {area.Min.x, area.Max.x - size.x})
		{
			for (float y : {middle, selection.Min.y - size.y, selection.Max.y})
			{
				const ImVec2 pos(x, ImClamp(y, area.Min.y, area.Max.y - size.y));
				ImRect overlap(pos, pos + size);
				overlap.ClipWith(selection);
				if (overlap.IsInverted() || overlap.GetArea() == 0)
					return pos;
				if (overlap.GetArea() < minimum)
				{
					minimum = overlap.GetArea();
					best = pos;
				}
			}
		}
		return best;
	}

	void KeepReview(ModuleScene& scene)
	{
		InspectorPlay* play = InspectorPlay::Current(scene);
		Authoring::KeepReport& report = Authoring::GetProject().lastKeep;
		if (!report.items.empty() && report.generation != scene.generation)
			report = {};
		const std::map<std::string, Authoring::KeepItem>& items = play ? play->Items() : report.items;
		if (items.empty())
			return;

		if (ImGui::SmallButton(play ? "Review Keep on Stop" : "Keep on Stop results"))
			ImGui::OpenPopup("##KeepReview");
		ImGui::SameLine();
		if (play)
		{
			ImGui::TextDisabled("%zu pending", items.size());
		}
		else
		{
			unsigned kept = 0, skipped = 0;
			for (const std::pair<const std::string, Authoring::KeepItem>& keyEntry : items)
			{
				const Authoring::KeepItem& item = keyEntry.second;
				if (!item.changed.empty())
					++kept;
				if (!item.skipped.empty())
					++skipped;
			}
			ImGui::TextWrapped("%u kept, %u skipped", kept, skipped);
		}
		ImGui::Separator();

		const ImVec2 limit = ImGui::GetMainViewport()->Size;
		ImGui::SetNextWindowSizeConstraints({0, 0}, {limit.x * .8f, limit.y * .7f});
		if (!ImGui::BeginPopup("##KeepReview"))
			return;
		ImGui::PushTextWrapPos(ImMin(ImGui::GetFontSize() * 30, limit.x * .75f));
		if (!play)
			ImGui::TextUnformatted("Keep on Stop results");
		else if (play->Captured())
			ImGui::TextUnformatted("Values captured before the game changed scenes. Remove any you no longer want.");
		else
			ImGui::TextUnformatted("These choices bring their final values back when you stop Play.");

		using Item = std::map<std::string, Authoring::KeepItem>::value_type;
		std::map<std::string, std::vector<const Item*>> groups;
		for (const std::pair<const std::string, Authoring::KeepItem>& item : items)
		{
			groups[item.second.object].push_back(&item);
		}
		std::string remove, removeObject;
		for (const std::pair<const std::string, std::vector<const std::pair<const std::string, Authoring::KeepItem>*>>& objectEntry : groups)
		{
			const std::string& object = objectEntry.first;
			const std::vector<const std::pair<const std::string, Authoring::KeepItem>*>& entries = objectEntry.second;
			ImGui::PushID(object.c_str());
			ImGui::Separator();
			if (play)
			{
				if (ImGui::SmallButton("Unmark object"))
					removeObject = object;
				ImGui::SetItemTooltip("Remove all Keep choices for this node");
				ImGui::SameLine();
			}
			ImGui::TextUnformatted(entries.front()->second.name.c_str());
			ImGui::Indent();
			for (const std::pair<const std::string, Authoring::KeepItem>* pair : entries)
			{
				const std::pair<const std::string, Authoring::KeepItem>& keyPair = *pair;
				const std::string& key = keyPair.first;
				const Authoring::KeepItem& item = keyPair.second;
				ImGui::PushID(key.c_str());
				if (play)
				{
					if (ImGui::SmallButton("Remove"))
						remove = key;
					ImGui::SameLine();
				}
				ImGui::TextUnformatted(item.label.c_str());
				if (!item.changed.empty())
					ImGui::Text("Kept %s", item.changed.c_str());
				if (!item.skipped.empty())
					ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_PlotHistogram), "Skipped (%s)", item.skipped.c_str());
				else if (!play && item.changed.empty())
					ImGui::TextDisabled("Unchanged");
				ImGui::PopID();
			}
			ImGui::Unindent();
			ImGui::PopID();
		}
		ImGui::PopTextWrapPos();
		if (play)
		{
			if (!remove.empty())
				play->Remove(remove);
			if (!removeObject.empty())
				play->RemoveObject(removeObject);
			if (!play->Any())
				ImGui::CloseCurrentPopup();
		}
		else if (ImGui::Button("Dismiss results"))
		{
			report = {};
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

WindowInspector::WindowInspector(const GameConfig& config, WindowLibrary* library)
	: config(config), library(library), panel(std::make_unique<Inspector::Panel>())
{
	name = "Inspector";
}
WindowInspector::~WindowInspector() = default;

void WindowInspector::Start()
{
	sceneInstance = SceneProperties::Instance();
}

void WindowInspector::DrawOptions()
{
	if (tabBarHidden && !previewObject && ImGui::MenuItem("Lock", nullptr, frozen, frozen || !target.empty()))
	{
		lockRequested = true;
	}
	ImGui::SeparatorText("Placement");
	if (ImGui::RadioButton("Adaptive", adaptive))
		SetAdaptive(true);
	if (ImGui::RadioButton("Manual", !adaptive))
		SetAdaptive(false);
	ImGui::SetItemTooltip("Manual placement is not constrained to the Scene view.");
	ImGui::Separator();
	if (ImGui::Checkbox("Show Debug", &showDebug))
		expandDebug = showDebug;
}

void WindowInspector::SetAdaptive(bool value)
{
	if (adaptive == value)
		return;
	adaptive = value;
	resetPlacement = true;
	waitingForSelection = false;
}

void WindowInspector::Open()
{
	if (!enabled || waitingForSelection)
		resetPlacement = true;
	waitingForSelection = false;
	explicitOpen = true;
}

void WindowInspector::LoadSettings(const pugi::xml_node& settings)
{
	showDebug = settings.attribute("showDebug").as_bool(false);
	column = settings.attribute("labelWidth").as_float(.36f);
	adaptive = settings.attribute("adaptive").as_bool(true);
	const ImVec2 pos(settings.attribute("manualX").as_float(), settings.attribute("manualY").as_float());
	const ImVec2 size(settings.attribute("manualWidth").as_float(), settings.attribute("manualHeight").as_float());
	if (std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(size.x) && std::isfinite(size.y) && size.x > 0 && size.y > 0)
	{
		manual = ImRect(pos, pos + size);
	}
}

void WindowInspector::SaveSettings(pugi::xml_node settings) const
{
	auto write = [&]<class Value>(const char* key, Value value)
	{
		if (!settings.attribute(key))
			settings.append_attribute(key);
		settings.attribute(key) = value;
	};
	write("showDebug", showDebug);
	write("labelWidth", column);
	write("adaptive", adaptive);
	if (manual.GetWidth() <= 0)
		return;
	write("manualX", manual.Min.x);
	write("manualY", manual.Min.y);
	write("manualWidth", manual.GetWidth());
	write("manualHeight", manual.GetHeight());
}

bool WindowInspector::Place(const WindowScene* sceneView, const std::vector<GameObject*>& objects, bool maximized)
{
	if (maximized && !adaptive)
		return true;
	if (EditorWorkspace::Docked(*this))
	{
		resetPlacement = true;
		return true;
	}
	const ImGuiViewportP* viewport = static_cast<ImGuiViewportP*>(ImGui::GetMainViewport());
	ImGuiWindow* window = ImGui::FindWindowByName(name.c_str());
	ImGuiDockNode* node = window ? window->DockNode : nullptr;
	// A floating tool has its own dock node for the tab buttons. Never move a split or a shared host.
	if (node && (!node->IsFloatingNode() || node->Windows.Size > 1))
	{
		resetPlacement = true;
		return true;
	}

	const ImVec2 origin = viewport->Pos;
	const bool opening = resetPlacement || !window || !window->WasActive;
	ImVec2 pos = origin, size{};
	if (node && node->HostWindow)
	{
		pos = node->Pos;
		size = node->Size;
	}
	else if (window)
	{
		pos = window->Pos;
		size = window->SizeFull;
	}
	const ImRect current(pos - origin, pos - origin + size);
	ImRect destination;
	if (!adaptive)
	{
		if (!opening || manual.GetWidth() <= 0)
		{
			if (window && window->WasActive)
				manual = current;
			resetPlacement = false;
			return true;
		}
		destination = manual;
	}
	else
	{
		const float scale = ImGui::GetFontSize() / 13.f;
		ImRect area = viewport->GetBuildWorkRect();
		if (sceneView)
			area.Min.y += SceneToolbar::Height();
		if (library && !library->hidden)
		{
			const float visible = library->enabled && !library->placementSource ? 1.f : library->drawer.visible;
			area.Max.y -= std::ceil(library->DrawerHeight() * visible);
		}
		area.Max.x -= rightInset;
		area.Expand(-std::round(12.f * scale));
		const ImVec2 minimum = ImGui::GetStyle().WindowMinSize;
		if (area.GetWidth() < minimum.x || area.GetHeight() < minimum.y)
			return false;
		if (maximized)
		{
			destination = area;
			destination.Translate(-origin);
		}
		else if (opening)
		{
			const ImVec2 desired = InitialSize(viewport->Size, scale);
			const ImRect selection = sceneView ? sceneView->SelectionBounds(objects) : ImRect(0, 0, -1, -1);
			// Open beside the docked panels when the Scene has the room.
			ImRect room = area;
			if (sceneView)
				room.ClipWith(sceneView->area);
			if (room.GetWidth() < desired.x)
				room = area;
			const ImVec2 start = ImTrunc(InitialPosition(room, desired, selection) - origin);
			preferred = ImRect(start, start + desired);
		}
		else
		{
			// Keep the user's drag and resize choices separate from temporary constraints such as the Library.
			const ImVec2 extent = size != applied.GetSize() ? size : preferred.GetSize();
			if (current.Min != applied.Min)
				preferred.Min = current.Min;
			preferred.Max = preferred.Min + extent;
		}
		if (!maximized)
		{
			area.Translate(-origin);
			const ImVec2 extent = ImMin(preferred.GetSize(), area.GetSize());
			const ImVec2 start = ImClamp(preferred.Min, area.Min, area.Max - extent);
			destination = ImRect(start, start + extent);
		}
	}
	if (!maximized)
	{
		applied = destination;
		resetPlacement = false;
	}
	if (node && node->HostWindow)
	{
		// ImGui creates docking hosts during NewFrame, before their individual tabs are submitted.
		if (current.Min != destination.Min)
		{
			node->Pos = origin + destination.Min;
			node->AuthorityForPos = ImGuiDataAuthority_DockNode;
		}
		if (size != destination.GetSize())
		{
			node->Size = destination.GetSize();
			node->AuthorityForSize = ImGuiDataAuthority_DockNode;
		}
	}
	else
	{
		ImGui::SetNextWindowPos(origin + destination.Min);
		ImGui::SetNextWindowSize(destination.GetSize());
	}
	return true;
}

bool WindowInspector::Inspects(const std::string& id) const
{
	return !showingAssets && std::ranges::find(pinned, id) != pinned.end();
}

bool WindowInspector::CanCapture() const
{
	if (!showingAssets)
		return true;
	FileSystemProperties* fs = FileSystemProperties::Instance();
	if (!mesh.empty())
	{
		ResourceMesh* resource = ResourceProperties::Instance()->Find<ResourceMesh>(mesh.c_str());
		if (!resource || !fs->CanAIRead(resource->GetAssetsFile()))
			return false;
	}
	return std::ranges::all_of(assets, [&](const std::string& path)
	{
		return fs->CanAIRead(path);
	});
}

void WindowInspector::PinSelection(const std::vector<GameObject*>& objects)
{
	pinnedAssets.clear();
	if (!frozen)
	{
		return;
	}
	if (!showingAssets)
	{
		pinned.clear();
		for (GameObject* object : objects)
		{
			pinned.push_back(object->uuid);
		}
		return;
	}
	for (const std::string& path : assets)
	{
		std::string id;
		for (const std::pair<const std::string, Resource*>& uuidEntry : ResourceProperties::Instance()->resources)
		{
			const std::string& uuid = uuidEntry.first;
			Resource* const& resource = uuidEntry.second;
			if (resource && resource->GetAssetsFile() == path && resource->GetType() != RESOURCE_TYPE::MESH)
			{
				id = uuid;
				break;
			}
		}
		pinnedAssets.push_back(id);
	}
}

void WindowInspector::Update()
{
	// Isolated previews supply their own geometry and do not participate in the editor workspace.
	DrawWorkspace(nullptr, nullptr);
}

void WindowInspector::DrawWorkspace(const WindowScene* sceneView, PanelMaximizer* maximizer)
{
	ModuleScene& scene = ScriptUI::Scene();
	std::vector<GameObject*> objects = previewObject ? std::vector<GameObject*>{previewObject} : EditorHierarchy::Selection();
	const bool selectionChanged = sceneRevision != sceneInstance->selectionRevision;
	if (library && !previewObject)
	{
		bool sceneChanged = document != scene.CurrentPath();
		if (sceneChanged && !showingAssets)
			frozen = false;
		if (sceneChanged || scene.Playing() != wasPlaying)
			panel->message.clear();
		document = scene.CurrentPath();
		wasPlaying = scene.Playing();
		const uint64_t latest = library->inspectionRevision;
		// Track selection changes even while locked. Unlock follows the most
		// recent selection, and a drag keeps its original drop target visible.
		bool dragging = ImGui::GetDragDropPayload() != nullptr;
		if (sceneChanged || selectionChanged)
			panel->followAssets = false;
		else if (assetRevision != latest)
			panel->followAssets = true;
		sceneRevision = sceneInstance->selectionRevision;
		assetRevision = latest;
		if (!frozen && !dragging)
		{
			showingAssets = panel->followAssets;
			if (showingAssets)
			{
				assets.clear();
				FileSystemProperties* fs = FileSystemProperties::Instance();
				for (const std::string& path : library->selected)
				{
					if (!fs->CanUserRead(path) || LibraryFiles::FindFolder(path))
						continue;
					assets.push_back(path);
				}
				mesh = library->inspectedMesh;
			}
		}
		if ((frozen || (dragging && !pinned.empty())) && !showingAssets)
		{
			objects.clear();
			for (const std::string& id : pinned)
				if (GameObject* node = Scripts::Find(sceneInstance->root, id))
					objects.push_back(node);
			if (objects.empty())
			{
				frozen = false;
				objects = EditorHierarchy::Selection();
			}
		}
	}
	if (showingAssets)
		objects.clear();
	if (!frozen)
	{
		pinned.clear();
		for (GameObject* o : objects)
			pinned.push_back(o->uuid);
	}
	if (!showingAssets)
		preview.reset();
	std::string next;
	if (showingAssets)
		next = assets.empty() ? mesh : assets.front();
	else if (!objects.empty())
		next = objects.front()->uuid;
	bool changed = target != next;
	if (changed)
	{
		target = next;
		panel->filter.clear();
		panel->message.clear();
	}
	if (!objects.empty())
	{
		const std::vector<GameObject*>::iterator active = std::ranges::find(objects, sceneInstance->GetSelectedGO());
		if (active != objects.end())
		{
			std::rotate(objects.begin(), active, objects.end());
		}
	}
	if (maximizer)
	{
		// Keep the panel enabled while waiting. Closing it or hiding the workspace then prevents an automatic return.
		const ImGuiWindow* window = ImGui::FindWindowByName(name.c_str());
		// A docked Inspector stays, so the Scene does not change size with each selection.
		if (!explicitOpen && adaptive && !EditorWorkspace::Docked(*this) && !frozen && !showingAssets && target.empty() && window &&
			window->WasActive && (changed || selectionChanged))
		{
			waitingForSelection = true;
		}
		explicitOpen = false;
		if (waitingForSelection && !target.empty())
		{
			waitingForSelection = false;
			keepFocus = true;
		}
		if (waitingForSelection || !Place(sceneView, objects, maximizer->Maximized() == this))
		{
			maximizer->Forget(*this);
			panel->materials.StoreFinishedEdit();
			return;
		}
	}
	if (!BeginWindow(ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
	{
		ImGui::End();
		panel->materials.StoreFinishedEdit();
		return;
	}
	std::string subject = mesh;
	for (const std::string& path : assets)
		subject += path;
	if (!showingAssets)
		subject.clear();
	for (const GameObject* object : objects)
		subject += object->uuid;
	const Inspector::ObjectPicker::Subject scope(subject);
	if (lockRequested)
	{
		frozen = !frozen;
	}
	const bool lockClicked = !previewObject && DrawLock(frozen, !target.empty());
	if (lockRequested || lockClicked)
	{
		PinSelection(objects);
	}
	lockRequested = false;
	if (!previewObject && (adaptive || !target.empty() || !maximizer))
		KeepReview(scene);
	if (!panel->message.empty())
	{
		if (ImGui::SmallButton("Dismiss"))
			panel->message.clear();
		ImGui::SameLine();
		ImGui::TextWrapped("%s", panel->message.c_str());
	}
	if (!objects.empty())
	{
		EditorHierarchy& tree = EditorProperties::Instance()->hierarchy;
		Inspector::Objects view{*panel, scene, column, objects};
		view.locked = std::ranges::any_of(objects, [&](GameObject* o)
		{
			return tree.Protected(o);
		});
		ImGui::BeginGroup();
		view.Header(config);
		ImGui::EndGroup();
		ImGui::Separator();
		if (ImGui::BeginChild("##Properties"))
		{
			if (showDebug)
			{
				if (expandDebug)
					ImGui::SetNextItemOpen(true);
				expandDebug = false;
				if (ImGui::CollapsingHeader("Debug"))
					for (GameObject* o : objects)
						ImGui::TextWrapped("%s  %s", o->name.c_str(), o->uuid.c_str());
			}
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {5, 2});
			view.Body();
			if (!view.drewSection && !panel->filter.empty() && objects.front()->parent)
				ImGui::TextDisabled("No matching properties");
			else if (!view.drewSection && objects.size() > 1)
				ImGui::TextDisabled("No common components");
			ImGui::PopStyleVar();
		}
		ImGui::EndChild();
		if (panel->closeRequested)
		{
			enabled = false;
			panel->closeRequested = false;
			if (maximizer)
				ImGui::SetWindowFocus(sceneView ? "Scene Editor" : "Game");
		}
		if (view.pending)
		{
			try
			{
				view.ExecutePending();
			}
			catch (const std::exception& e)
			{
				view.Error(e.what());
			}
		}
	}
	else if (showingAssets && (!assets.empty() || !mesh.empty()))
	{
		if (assets.size() > 1)
			ImGui::TextWrapped("%zu items", assets.size());
		else
			ImGui::TextWrapped("%s", mesh.empty() ? assets.front().c_str() : "Mesh");
		ImGui::Separator();
		if (ImGui::BeginChild("##Assets"))
		{
			if (changed)
				ImGui::SetScrollY(0);
			try
			{
				DrawAssets();
			}
			catch (const std::exception& e)
			{
				ImGui::TextWrapped("%s", e.what());
			}
		}
		ImGui::EndChild();
	}
	else
		preview.reset();
	ImGui::End();
	panel->materials.StoreFinishedEdit();
}

bool WindowInspector::HasOptions() const
{
	return true;
}
