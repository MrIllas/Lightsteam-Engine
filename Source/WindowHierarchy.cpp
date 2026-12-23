#include "WindowHierarchy.h"
#include "PrefabEditor.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"
#include "ImGui/imgui_internal.h"
#include "WindowCodeEditor.h"

#include "ModuleScene.h"
#include "ModuleEditor.h"
#include "GameObject.h"

#include "Primitives.h"
#include "ComponentCamera.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTexture.h"
#include "ComponentCamera.h"

WindowHierarchy::WindowHierarchy(bool enabled) : Window(enabled)
{
	name = "Hierarchy";
	winHover = true;
}

WindowHierarchy::~WindowHierarchy()
{
}

void WindowHierarchy::Start()
{
	sceneInstance = SceneProperties::Instance();
}

void WindowHierarchy::Update()
{
	if (BeginWindow())
	{
		if (sceneInstance->root != nullptr)
		{
			auto* hovered = DisplayGameObject(sceneInstance->root);
			if (dropped)
			{
				dropped->SetParent(dropParent);
				dropped = dropParent = nullptr;
			}
			if (!ScriptUI::Scene().Playing() && ImGui::BeginPopupContextWindow("HierarchyMenu", ImGuiPopupFlags_NoOpenOverExistingPopup | ImGuiPopupFlags_MouseButtonRight))
			{
				if (ImGui::IsWindowAppearing()) contextNode = hovered ? hovered->uuid : "";
				auto* target = contextNode.empty() ? nullptr : Scripts::Find(sceneInstance->root, contextNode);
				if (target || contextNode.empty()) RightClickMenuContent(target);
				else ImGui::CloseCurrentPopup();
				ImGui::EndPopup();
			}
		}
	}
	ImGui::End();
}

GameObject* WindowHierarchy::DisplayGameObject(GameObject* go)
{
	GameObject* toReturn = nullptr;

	ImGuiTreeNodeFlags nodeFlags = ImGuiDockNodeFlags_None;
	nodeFlags += ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_DefaultOpen;

	if (go->selected) nodeFlags += ImGuiTreeNodeFlags_Selected;
	if (!go->HasChildren()) nodeFlags |= ImGuiTreeNodeFlags_Leaf;

	// Recursive Display
	const bool highlight = go->selected && EditorProperties::Instance()->colorMode == COLORMODE::LightsteamEmber;
	if (highlight)
	{
		ImGui::PushStyleColor(ImGuiCol_Header, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive));
	}
	if (expandNode == go->uuid)
	{
		ImGui::SetNextItemOpen(true);
		expandNode.clear();
	}
	const bool linked = !go->prefab.is_null();
	const auto pos = ImGui::GetCursorScreenPos();
	const bool unsaved = go == sceneInstance->root && sceneDirty && sceneDirty();
	const bool nodeOpen = ImGui::TreeNodeEx(go->GetUUName().c_str(), nodeFlags, "%s%s%s",
		linked ? "     " : "", go->name.c_str(), unsaved ? "*" : "");
	if (linked)
	{
		const float unit = ImGui::GetFontSize() * .42f;
		const ImVec2 center(pos.x + ImGui::GetTreeNodeToLabelSpacing() + unit, pos.y + ImGui::GetTextLineHeight() * .5f);
		auto color = ImGui::GetColorU32(go->prefab.contains("Missing") ? ImGuiCol_PlotHistogram : ImGuiCol_TextLink);
		auto draw = ImGui::GetWindowDrawList();
		draw->AddNgon(center, unit, color, 6, 1.5f);
		for (int i = 0; i < 3; ++i)
		{
			float angle = i * 2.0943951f;
			draw->AddLine(center, ImVec2(center.x + cosf(angle) * unit, center.y + sinf(angle) * unit), color);
		}
	}
	if (ImGui::IsItemHovered()) toReturn = go;
	if (highlight)
	{
		ImGui::PopStyleColor();
		const auto start = ImGui::GetItemRectMin();
		ImGui::GetWindowDrawList()->AddRectFilled(start, {start.x + 3, ImGui::GetItemRectMax().y},
			ImGui::GetColorU32(ImGuiCol_TabSelectedOverline));
	}
	if (ImGui::IsItemClicked()) GetSelectedNode(go);
	if (!ScriptUI::Scene().Playing())
	{

#pragma region Drag n Drop
		// Drag
		if (sceneInstance->root != go)
		{
			if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None))
			{
				ImGui::SetDragDropPayload("Nodes", go->uuid.c_str(), go->uuid.size() + 1);
				ImGui::TextUnformatted(go->name.c_str());
				ImGui::EndDragDropSource();
			}
		}

		// Drop
		if (ImGui::BeginDragDropTarget())
		{
			if (auto payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
			{
				PrefabEditor::Drop(static_cast<const char*>(payload->Data), go);
			}
			if (auto payload = ImGui::AcceptDragDropPayload("Nodes"))
			{
				dropped = Scripts::Find(sceneInstance->root, static_cast<const char*>(payload->Data));
				dropParent = go;
			}
			ImGui::EndDragDropTarget();
		}
#pragma endregion Drag n Drop
	}
	if (nodeOpen)
	{
		for (int i = 0; i < go->children.size(); ++i)
		{
			GameObject* aux = DisplayGameObject(go->children[i]);
			if (aux != nullptr) toReturn = aux;
		}

		ImGui::TreePop();
	}
	return toReturn;
}

void WindowHierarchy::RightClickMenuContent(GameObject* go)
{
	GameObject* auxGO = nullptr;
	if (go == nullptr) auxGO = sceneInstance->root;
	else auxGO = go;

	if (ImGui::BeginMenu("Nodes"))
	{
		GameObject* newGO = nullptr;

		if (ImGui::MenuItem("Empty Node")) auxGO->AddChildren(new GameObject("Empty Node", false));
		if (ImGui::MenuItem("Spatial Node")) auxGO->AddChildren(new GameObject("Spatial Node"));
		if (ImGui::MenuItem("Mesh Node"))
		{
			newGO = new GameObject("Mesh Node");
			newGO->CreateComponent(MESH_RENDERER);
			newGO->CreateComponent(MATERIAL);
			auxGO->AddChildren(newGO);
		}

		if (ImGui::MenuItem("Camera Node"))
		{
			newGO = new GameObject("Camera Node");
			newGO->CreateComponent(CAMERA);
			auxGO->AddChildren(newGO);
		}

		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Primitives"))
	{
		for (const auto& shape : Primitives::shapes)
		{
			if (ImGui::MenuItem(shape.name) && Primitives::Place(shape, auxGO))
			{
				expandNode = auxGO->uuid;
			}
		}
		ImGui::EndMenu();
	}

	if (ImGui::MenuItem("Save as Prefab...", nullptr, false, auxGO != sceneInstance->root))
	{
		auto fs = FileSystemProperties::Instance();
		auto folder = fs->currentFolder;
		PrefabEditor::SaveAs(*auxGO, folder && !folder->ReadOnly() ? *folder : *fs->rootFolder);
	}
	bool prefabRoot = ScriptUI::Scene().editingPrefab && auxGO->parent == sceneInstance->root && sceneInstance->root->children.size() == 1;
	if (ImGui::MenuItem("DELETE", nullptr, false, auxGO != sceneInstance->root && !prefabRoot))
	{
		LOG(LOG_TYPE::ATTENTION, "GO '%s' and children deleted.", auxGO->name.c_str());
		auxGO->DeleteGameObject();
		RELEASE(auxGO);
	}
}
void WindowHierarchy::GetSelectedNode(GameObject* go)
{
	cleanSelected = true;

	cleanSelected = CleanSelected(sceneInstance->root);
	go->selected = true;
}

bool WindowHierarchy::CleanSelected(GameObject* go)
{
	if (!cleanSelected) return false;

	go->selected = false;
	if (go->HasChildren())
	{
		for (int i = 0; i < go->children.size(); ++i)
		{
			CleanSelected(go->children[i]);
		}
	}
	return false;
}
