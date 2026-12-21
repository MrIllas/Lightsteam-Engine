#include "WindowScene.h"
#include "GameTime.h"
#include <stdint.h>

#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "FrameBuffer.h"

#include "Camera.h"
#include "GameObject.h"
#include "ComponentTransform.h"

#include "MathGeoLib/include/Math/float2.h"
#include "ImGui/imgui_internal.h"

#include "ImGuizmo/ImGuizmo.h"

#include "ProjectFolder.h"
#include "ResourceModel.h"
#include "MeshImporter.h"

WindowScene::WindowScene(bool enabled) : Window(enabled)
{
	name = "Scene";
	windowSize = { 0, 0 };

	camInstance = CameraProperties::Instance();
	sceneInstance = SceneProperties::Instance();
	editorInstance = EditorProperties::Instance();
	resourceInstance = ResourceProperties::Instance();
}

WindowScene::~WindowScene()
{
	//renderer->CleanUp();
	//RELEASE(renderer);
}

void WindowScene::Start()
{
	camInstance->editorCamera.SetRenderer({ windowSize.x, windowSize.y });
}

void WindowScene::Update()
{
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar;
	flags |= ImGuiWindowFlags_NoScrollWithMouse;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f,0.0f));
	if (ImGui::Begin(name.c_str(), &enabled, flags))
	{
		ImVec2 winPos = ImGui::GetWindowPos();
		ImVec2 winSize = ImGui::GetWindowSize();
		winSize.x += winPos.x;
		winSize.y += winPos.y;

		if (windowSize.x > 0 && windowSize.y > 0 && ImGui::IsMouseHoveringRect(winPos, winSize))
		{
			ImVec2 mouseGlobalPos = ImGui::GetMousePos();
			float2 normMousePos = float2(mouseGlobalPos.x - winPos.x, mouseGlobalPos.y - winPos.y - ImGui::GetFrameHeight());

			camInstance->isMouseOnScene = true;
			camInstance->mouseScreenPos.x = ((normMousePos.x / windowSize.x) - 0.5) * 2.0f;
			camInstance->mouseScreenPos.y = ( (1.0f -(normMousePos.y / windowSize.y)) - 0.5) * 2.0f;

		}
		else camInstance->isMouseOnScene = false;

		ImVec2 aux = ImGui::GetContentRegionAvail();

		if (aux.x > 0 && aux.y > 0 && (aux.x != windowSize.x || aux.y != windowSize.y))
		{
			windowSize.x = aux.x;
			windowSize.y = aux.y;
			camInstance->editorCamera.SetAspectRatio(windowSize.x / windowSize.y);

			if (camInstance->editorCamera.renderer == nullptr)
			{
				camInstance->editorCamera.SetRenderer({ windowSize.x, windowSize.y });
			}
			else
			{
				camInstance->editorCamera.renderer->Resize({ windowSize.x, windowSize.y });
			}
		}
		RenderSpace();
		Guizmo(camInstance->editorCamera, sceneInstance->GetSelectedGO());


		
	}
	ImGui::End();
	ImGui::PopStyleVar();
}

void WindowScene::RenderSpace()
{
	//float aux = (ImGui::GetWindowHeight()+20 - windowSize.y) * 0.5f;

	//Render Framebuffer
	//ImGui::SetCursorPosY(aux);


	ImTextureID texID = (ImTextureID)(intptr_t)camInstance->editorCamera.renderer->GetFrameBufffer()->GetTextureBuffer();
	ImGui::Image(texID, windowSize, ImVec2(0, 1), ImVec2(1, 0));
	if (GameTime::IsStopped()) DropTarget();
}

void WindowScene::Guizmo(Camera& cam, GameObject* go)
{
	if (go == nullptr) return;
	ComponentTransform* transform = go->GetComponent<ComponentTransform>(TRANSFORM);
	if (transform == nullptr) return;

	//ImGuizmo::Enable(true);


	ImGuizmo::SetDrawlist();

	float x = ImGui::GetWindowPos().x;
	float y = ImGui::GetWindowPos().y;
	float w = windowSize.x;
	float h = windowSize.y;
	//Guizmo

	float4x4 aux = transform->GetLocalMatrix();

	ImGuizmo::SetRect(x, y, w, h);
	if (ImGuizmo::Manipulate(cam.GetViewMatrix(), cam.GetProjectionMatrix(), (ImGuizmo::OPERATION) sceneInstance->GetGuizmoOperation(), ImGuizmo::WORLD, &aux.v[0][0]))
	{
		aux.Transpose();
		transform->SetWorldMatrix(aux);
	}
		
}

void WindowScene::DropTarget()
{
	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
		{
			IM_ASSERT(payload->DataSize == sizeof(ProjectItem));
			const ProjectItem item = *static_cast<const ProjectItem*>(payload->Data);

			switch (str2int(item.extension.c_str()))
			{
				case str2int("FBX"):
				case str2int("fbx"):
				case str2int("DAE"):
				case str2int("dae"):

					ResourceModel* res = (ResourceModel*)resourceInstance->resources[item.resUuid];

					GameObject* go = MeshImporter::ImportFromProject(res);

					//res.I

					if (go) sceneInstance->root->AddChildren(go);
					break;
			}

			
		}

		ImGui::EndDragDropTarget();
	}
}
