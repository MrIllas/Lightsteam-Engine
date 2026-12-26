#include "WindowInspector.h"
#include "InspectorComponents.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "GameObject.h"
#include "ModuleEditor.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ResourceMesh.h"
#include "imgui_internal.h"
#include <algorithm>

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
	if (ImGui::Checkbox("Show Debug", &showDebug)) expandDebug = showDebug;
}

bool WindowInspector::Inspects(const std::string& id) const
{
	return !showingAssets && std::ranges::find(pinned, id) != pinned.end();
}

bool WindowInspector::CanCapture() const
{
	if (!showingAssets) return true;
	auto* fs = FileSystemProperties::Instance();
	if (!mesh.empty())
	{
		auto* resource = ResourceProperties::Instance()->Find<ResourceMesh>(mesh.c_str());
		if (!resource || !fs->CanAIRead(resource->GetAssetsFile())) return false;
	}
	return std::ranges::all_of(assets, [&](auto& path) { return fs->CanAIRead(path); });
}

void WindowInspector::LockButton(const std::vector<GameObject*>& objects)
{
	auto icon = ImGui::GetLabelIcon(frozen ? "Hierarchy.lock" : "Hierarchy.lock-open");
	float size = ImGui::GetFontSize();
	if (icon ? ImGui::ImageButton("##Lock", icon, {size, size}) : ImGui::Button(frozen ? "Unlock" : "Lock"))
	{
		frozen = !frozen;
		pinnedAssets.clear();
		if (frozen && showingAssets)
		{
			for (auto& path : assets)
			{
				std::string id;
				for (auto& [uuid, resource] : ResourceProperties::Instance()->resources)
					if (resource && resource->GetAssetsFile() == path && resource->GetType() != RESOURCE_TYPE::MESH)
					{
						id = uuid;
						break;
					}
				pinnedAssets.push_back(id);
			}
		}
		if (frozen && !showingAssets)
		{
			pinned.clear();
			for (auto* object : objects)
				pinned.push_back(object->uuid);
		}
	}
	ImGui::SetItemTooltip("%s", frozen ? "Unlock Inspector" : "Lock Inspector to this selection");
}

void WindowInspector::Update()
{
	if (!BeginWindow(ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
	{
		ImGui::End();
		panel->materials.StoreFinishedEdit();
		return;
	}
	auto& scene = ScriptUI::Scene();
	auto objects = previewObject ? std::vector<GameObject*>{previewObject} : EditorHierarchy::Selection();
	if (library && !previewObject)
	{
		bool sceneChanged = document != scene.CurrentPath();
		if (sceneChanged && !showingAssets) frozen = false;
		if (sceneChanged || scene.Playing() != wasPlaying) panel->message.clear();
		document = scene.CurrentPath();
		wasPlaying = scene.Playing();
		auto latest = library->inspectionRevision;
		// Track selection changes even while locked. Unlock follows the most
		// recent selection, and a drag keeps its original drop target visible.
		bool dragging = ImGui::GetDragDropPayload() != nullptr;
		if (sceneChanged || sceneRevision != sceneInstance->selectionRevision)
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
				assets.assign(library->selected.begin(), library->selected.end());
				if (assets.empty() && !library->inspectedFolder.empty()) assets.push_back(library->inspectedFolder);
				mesh = library->inspectedMesh;
			}
		}
		if ((frozen || (dragging && !pinned.empty())) && !showingAssets)
		{
			objects.clear();
			for (auto& id : pinned)
				if (auto* node = Scripts::Find(sceneInstance->root, id)) objects.push_back(node);
			if (objects.empty())
			{
				frozen = false;
				objects = EditorHierarchy::Selection();
			}
		}
	}
	if (showingAssets) objects.clear();
	if (!frozen)
	{
		pinned.clear();
		for (auto* o : objects)
			pinned.push_back(o->uuid);
	}
	if (!showingAssets) preview.reset();
	std::string next = showingAssets ? (assets.empty() ? mesh : assets.front()) : objects.empty() ? "" : objects.front()->uuid;
	bool changed = target != next;
	if (changed)
	{
		target = next;
		panel->filter.clear();
		panel->message.clear();
	}
	if (!panel->message.empty())
	{
		if (ImGui::SmallButton("Dismiss")) panel->message.clear();
		ImGui::SameLine();
		ImGui::TextWrapped("%s", panel->message.c_str());
	}
	if (!objects.empty())
	{
		auto& tree = EditorProperties::Instance()->hierarchy;
		Inspector::Objects view{*panel, scene, column, objects};
		view.locked = std::ranges::any_of(objects, [&](auto* o) { return tree.Protected(o); });
		if (auto* active = sceneInstance->GetSelectedGO(); active && std::ranges::find(objects, active) != objects.end())
			std::rotate(objects.begin(), std::ranges::find(objects, active), objects.end());
		if (!previewObject)
		{
			LockButton(objects);
			ImGui::SameLine();
		}
		ImGui::BeginGroup();
		view.Header(config);
		ImGui::EndGroup();
		ImGui::Separator();
		if (ImGui::BeginChild("##Properties"))
		{
			if (changed) ImGui::SetScrollY(0);
			if (showDebug)
			{
				if (expandDebug) ImGui::SetNextItemOpen(true);
				expandDebug = false;
				if (ImGui::CollapsingHeader("Debug"))
					for (auto* o : objects)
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
		if (view.pending) try
			{
				view.pending();
			}
			catch (const std::exception& e)
			{
				view.Error(e.what());
			}
	}
	else if (showingAssets && (!assets.empty() || !mesh.empty()))
	{
		LockButton(objects);
		ImGui::SameLine();
		ImGui::TextWrapped("%s", assets.size() > 1 ? (std::to_string(assets.size()) + " items").c_str()
								 : mesh.empty()	   ? assets.front().c_str()
												   : "Mesh");
		ImGui::Separator();
		if (ImGui::BeginChild("##Assets"))
		{
			if (changed) ImGui::SetScrollY(0);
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
	else preview.reset();
	ImGui::End();
	panel->materials.StoreFinishedEdit();
}
