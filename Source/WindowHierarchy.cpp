#include "WindowHierarchy.h"
#include "WindowCodeEditor.h"

#include "ModuleScene.h"
#include "ModuleEditor.h"
#include "GameObject.h"

#include "MeshImporter.h"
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
	if (ImGui::Begin(name.c_str(), &enabled))
	{
		if (sceneInstance->root != nullptr)
		{
			DisplayGameObject(sceneInstance->root);

			if (!ScriptUI::scene().Playing()) RightClickMenuContextWindow();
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

	//Recursive Display
	const bool highlight = go->selected && EditorProperties::Instance()->colorMode == COLORMODE::LightsteamEmber;
	if (highlight)
		ImGui::PushStyleColor(ImGuiCol_Header, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive));
	const bool nodeOpen = ImGui::TreeNodeEx(go->GetUUName().c_str() , nodeFlags, go->name.c_str());
	if (highlight)
	{
		ImGui::PopStyleColor();
		const auto start = ImGui::GetItemRectMin();
		ImGui::GetWindowDrawList()->AddRectFilled(start, {start.x + 3, ImGui::GetItemRectMax().y},
			ImGui::GetColorU32(ImGuiCol_TabSelectedOverline));
	}
	if (nodeOpen)
	{
		if (ImGui::IsItemClicked()) { GetSelectedNode(go); }
		if (ImGui::IsItemHovered()) { toReturn = go; }

		if (!ScriptUI::scene().Playing()) RightClickMenuContextItem(go);

#pragma region Drag n Drop
		//Drag
		if (sceneInstance->root != go)
		{
			if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None))
			{
				ImGui::SetDragDropPayload("Nodes", go->uuid.c_str(), go->uuid.size()+1);
				ImGui::Text(go->name.c_str());
				dropGO = go;
				ImGui::EndDragDropSource();
			}
		}

		//Drop
		if (ImGui::BeginDragDropTarget())
		{
			if (auto payload = ImGui::AcceptDragDropPayload("Nodes"))
			{
				if (!ScriptUI::scene().Playing()) if (auto node=Scripts::find(sceneInstance->root,static_cast<const char*>(payload->Data))) node->SetParent(go);

				dropGO = nullptr;
			}
			ImGui::EndDragDropTarget();
		}
#pragma endregion Drag n Drop

		for (int i = 0; i < go->children.size(); ++i)
		{
			GameObject* aux = DisplayGameObject(go->children[i]);
			if (aux != nullptr) toReturn = aux;
		}

		ImGui::TreePop();
	}	
	return toReturn;
}

void WindowHierarchy::RightClickMenuContextItem(GameObject* go)
{
	if (ImGui::IsPopupOpen("Nodes##Window")) return;
	if (hoverGO != nullptr && hoverGO != go) return;
	bool pop = ImGui::BeginPopupContextItem("Nodes##Item", ImGuiPopupFlags_NoOpenOverExistingPopup | ImGuiPopupFlags_MouseButtonRight);

	if (pop)
	{
		if (hoverGO == nullptr) hoverGO = go;
		RightClickMenuContent(go);
		
		ImGui::EndPopup();
	}

	if (!ImGui::IsPopupOpen("Nodes##Item")) hoverGO = nullptr;
}

void WindowHierarchy::RightClickMenuContextWindow()
{
	if (ImGui::IsPopupOpen("Nodes##Item")) return;

	bool pop = ImGui::BeginPopupContextWindow("Nodes##Window", ImGuiPopupFlags_NoOpenOverExistingPopup | ImGuiPopupFlags_MouseButtonRight);
	if (pop)
	{
		RightClickMenuContent(nullptr);

		ImGui::EndPopup();
	}
}

void WindowHierarchy::RightClickMenuContent(GameObject* go)
{
	GameObject* auxGO = nullptr;
	if (go == nullptr) auxGO = sceneInstance->root;
	else auxGO = go;

	if (ImGui::BeginMenu("Nodes"))
	{
		GameObject* newGO = nullptr;

		if (ImGui::MenuItem("Empty Node"))  auxGO->AddChildren(new GameObject("Empty Node", false));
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

		/*if (ImGui::BeginMenu("Primitive Node"))
		{
			if (ImGui::MenuItem("Cube")) MeshImporter::ImportFromProject();
			if (ImGui::MenuItem("Sphere")) MeshImporter::ImportMesh("Assets/Primitives/Sphere.fbx", auxGO);
			if (ImGui::MenuItem("Plane")) MeshImporter::ImportMesh("Assets/Primitives/Plane.fbx", auxGO);
			if (ImGui::MenuItem("Pyramid")) MeshImporter::ImportMesh("Assets/Primitives/Pyramid.fbx", auxGO);
			if (ImGui::MenuItem("Cylinder")) MeshImporter::ImportMesh("Assets/Primitives/Cylinder.fbx", auxGO);
			if (ImGui::MenuItem("Capsule")) MeshImporter::ImportMesh("Assets/Primitives/Capsule.fbx", auxGO);
			ImGui::EndMenu();
		}*/

		ImGui::EndMenu();
	}

	if (ImGui::MenuItem("DELETE", 0, false, go == nullptr ? false : true))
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
