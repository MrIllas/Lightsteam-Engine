#include "WindowScene.h"
#include "PrefabEditor.h"
#include "Application.h"
#include "GameTime.h"
#include <stdint.h>

#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "FrameBuffer.h"

#include "Camera.h"
#include "GameObject.h"

#include "MathGeoLib/include/Math/float2.h"
#include "ImGui/imgui_internal.h"

#include "Gizmos/Gizmos.h"
#include "PhysicsGizmos.h"
#include "PlayerAPI.h"
#include "Authoring.h"

#include "ResourceModel.h"
#include "MeshImporter.h"
#include "Primitives.h"
#include <algorithm>

WindowScene::WindowScene(Application& application, bool enabled) : Window(enabled), app(application)
{
	name = "Scene";
	windowSize = {0, 0};

	camInstance = CameraProperties::Instance();
	sceneInstance = SceneProperties::Instance();
	editorInstance = EditorProperties::Instance();
	resourceInstance = ResourceProperties::Instance();
}

WindowScene::~WindowScene()
{
	// renderer->CleanUp();
	// RELEASE(renderer);
}

void WindowScene::Start()
{
	camInstance->editorCamera.SetRenderer({windowSize.x, windowSize.y});
}

void WindowScene::Update()
{
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
	if (BeginWindow(flags, {0.0f, 0.0f}))
	{
		ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0.0f);
		ImGui::BeginChild("Scene##Toolbar", {0, ImGui::GetFrameHeight()}, 0, flags);
		ImGui::SetCursorPosX(ImGui::GetStyle().WindowPadding.x + ImGui::GetStyle().ItemInnerSpacing.x);
		ImGui::Checkbox("Show colliders", &showColliders);
		ImGui::SetItemTooltip("Outlines every collider. Selected objects always show theirs.");
		ImGui::EndChild();
		ImGui::Separator();
		ImGui::PopStyleVar();

		if (ImGui::BeginChild("Scene##Viewport", {0, 0}, 0, flags))
		{
			RenderSpace();
		}
		ImGui::EndChild();
	}
	ImGui::End();
}

void WindowScene::RenderSpace()
{
	const ImVec2 size = ImGui::GetContentRegionAvail();
	if (size.x < 1 || size.y < 1) return;
	if (size.x != windowSize.x || size.y != windowSize.y)
	{
		windowSize = size;
		camInstance->editorCamera.ResizeTarget({size.x, size.y});
	}

	ImTextureID texID = (ImTextureID)(intptr_t)camInstance->editorCamera.renderer->GetFrameBufffer()->GetTextureBuffer();
	ImGui::Image(texID, windowSize, ImVec2(0, 1), ImVec2(1, 0));
	ImVec2 origin = ImGui::GetItemRectMin();
	origin.x += ImGui::GetStyle().ImageBorderSize;
	origin.y += ImGui::GetStyle().ImageBorderSize;
	const bool hovered = ImGui::IsItemHovered();
	if (GameTime::IsStopped()) DropTarget();
	if (hovered)
	{
		app.scene->SceneControls();
		app.camera->SceneCameraInput();
	}

	Gizmos::Begin(camInstance->editorCamera, {origin.x, origin.y}, {size.x, size.y}, hovered);
	Gizmos::color = float4(1, 0, 0, 1);
	for (auto component : camInstance->gameCameras)
	{
		if (!component->Eligible() || EditorProperties::Instance()->hierarchy.Hidden(component->owner)) continue;
		component->SyncTransform();
		auto& f = component->camera.frustum;
		auto rotation = Quat(f.WorldMatrix()) * Quat::RotateY(math::pi);
		Gizmos::DrawFrustum(f.pos, rotation, math::RadToDeg(f.verticalFov), f.nearPlaneDistance,
			(std::min)(10.f, f.farPlaneDistance), tanf(f.horizontalFov * .5f) / tanf(f.verticalFov * .5f));
	}
	DrawPhysics();
	auto selected = sceneInstance->GetSelectedGO();
	PlayerAPI::DrawDebugLines();
	if (EditorProperties::Instance()->hierarchy.Hidden(selected)) selected = nullptr;
	Authoring::GetProject().DrawGizmos(app, selected ? selected->uuid : "");
	if (GameTime::IsStopped()) EditorHierarchy::Handle(sceneInstance->GetGuizmoOperation());
	Gizmos::End();

	if (hovered && !Gizmos::CapturesMouse() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		const ImVec2 mouse = ImGui::GetMousePos();
		const auto ray = camInstance->editorCamera.ScreenPointToRay({2.0f * (mouse.x - origin.x) / windowSize.x - 1.0f,
			1.0f - 2.0f * (mouse.y - origin.y) / windowSize.y});
		sceneInstance->Intersect(sceneInstance->root, ray);
	}
}

void WindowScene::DrawPhysics()
{
	auto& hierarchy = EditorProperties::Instance()->hierarchy;
	auto drawAll = [&](auto& self, GameObject* object) -> void
	{
		if (!object->active || hierarchy.Hidden(object)) return;
		PhysicsGizmos::DrawColliders(object);
		for (auto* child : object->children)
		{
			self(self, child);
		}
	};
	if (showColliders) drawAll(drawAll, sceneInstance->root);
	for (auto* object : EditorHierarchy::Selection())
	{
		if (hierarchy.Hidden(object)) continue;
		PhysicsGizmos::DrawColliders(object);
		PhysicsGizmos::DrawJoints(object);
	}
}

void WindowScene::DropTarget()
{
	if (editorInstance->hierarchy.Locked(sceneInstance->root)) return;
	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
		{
			PrefabEditor::Drop(static_cast<const char*>(payload->Data), sceneInstance->root);
			if (auto* model = resourceInstance->Find<ResourceModel>(static_cast<const char*>(payload->Data)))
			{
				const auto path = model->GetAssetsFile();
				const auto* primitive = std::ranges::find_if(Primitives::shapes, [&](const auto& shape)
				{
					return path == std::string(Primitives::folder) + "/" + shape.file;
				});
				if (primitive != std::end(Primitives::shapes))
				{
					Primitives::Place(*primitive, sceneInstance->root);
				}
				else if (auto* go = MeshImporter::ImportFromProject(model))
				{
					sceneInstance->root->AddChildren(go);
				}
			}
		}

		ImGui::EndDragDropTarget();
	}
}
