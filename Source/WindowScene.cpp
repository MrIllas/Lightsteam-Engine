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
#include "ImGuizmo/ImGuizmo.h"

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
	auto* renderer = camInstance->editorCamera.renderer;
	if (renderer && renderer->overlay == &display) renderer->overlay = nullptr;
	if (app.SaveOnExit()) settings.Save();
}

void WindowScene::Start()
{
	auto& camera = camInstance->editorCamera;
	camera.SetRenderer({windowSize.x, windowSize.y});
	if (camera.frustum.pos.Equals(camera.reference))
	{
		camera.Move(camera.reference + float3(5, 4, -7));
		camera.LookAt(camera.reference);
	}
	settings.Load();
}

void WindowScene::Update()
{
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
	if (BeginWindow(flags, {0.0f, 0.0f}))
	{
		const float spacing = ImGui::GetStyle().ItemSpacing.y;
		ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0.0f);
		ImGui::PushStyleColor(ImGuiCol_Separator, ImGui::GetStyleColorVec4(ImGuiCol_SeparatorActive));
		ImGui::BeginChild("Scene##Toolbar", {0, ImGui::GetFrameHeight()}, 0, flags);
		ImGui::SetCursorPosX(ImGui::GetStyle().WindowPadding.x + ImGui::GetStyle().ItemInnerSpacing.x);
		settings.RefreshScripts();
		ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, spacing);
		toolbar.Draw(settings, *sceneInstance);
		ImGui::PopStyleVar();
		ImGui::EndChild();
		ImGui::Separator();
		ImGui::PopStyleColor();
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
	auto& camera = camInstance->editorCamera;
	camera.drawMode = settings.mode;
	camera.renderer->overlay = &display;
	bool hovered = ImGui::IsItemHovered();
	auto* list = ImGui::GetWindowDrawList();
	ImDrawListSplitter channels;
	channels.Split(list, 2);
	channels.SetCurrentChannel(list, 1);
	const bool overWidget = navigation.Update(camera, origin, windowSize, hovered && !transform.Dragging(), settings.locked);
	channels.SetCurrentChannel(list, 0);
	hovered = hovered && !overWidget;
	if (GameTime::IsStopped() && !overWidget) DropTarget();
	if (hovered && !transform.Dragging())
	{
		Controls();
		const float previousSpeed = settings.flySpeed;
		app.camera->SceneCameraInput(settings.locked, settings.flySpeed);
		if (settings.flySpeed != previousSpeed) showFlySpeedUntil = ImGui::GetTime() + 1.0;
		if (ImGui::GetTime() < showFlySpeedUntil) ImGui::SetTooltip("Fly speed  %.2f units/s", settings.flySpeed);
	}

	Gizmos::Begin(camera, {origin.x, origin.y}, {size.x, size.y}, hovered);
	Gizmos::Detail::view.snaps = settings.Snapping();
	auto* icon = gizmos.Draw(app, settings);
	if (GameTime::IsStopped()) transform.Draw(settings, app.scene->generation);
	Gizmos::End();
	channels.Merge(list);

	if (hovered && !Gizmos::CapturesMouse() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		if (icon)
		{
			sceneInstance->Select(icon, ImGui::GetIO().KeyCtrl);
			return;
		}
		const ImVec2 mouse = ImGui::GetMousePos();
		const auto ray = camera.ScreenPointToRay({2.0f * (mouse.x - origin.x) / windowSize.x - 1.0f,
			1.0f - 2.0f * (mouse.y - origin.y) / windowSize.y});
		if (!sceneInstance->Intersect(sceneInstance->root, ray))
		{
			sceneInstance->UnselectGO();
		}
	}
}

void WindowScene::Controls()
{
	auto& io = ImGui::GetIO();
	if (io.WantTextInput || io.KeyCtrl || io.KeyAlt || io.KeySuper || io.MouseDown[1] || io.MouseDown[0]) return;
	if (ImGui::IsKeyPressed(ImGuiKey_W, false)) settings.operation = ImGuizmo::TRANSLATE;
	if (ImGui::IsKeyPressed(ImGuiKey_E, false)) settings.operation = ImGuizmo::ROTATE;
	if (ImGui::IsKeyPressed(ImGuiKey_R, false)) settings.operation = ImGuizmo::SCALE;
	if (!io.KeyShift)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) settings.center = !settings.center;
		if (ImGui::IsKeyPressed(ImGuiKey_X, false)) settings.space = SceneSpace((int(settings.space) + 1) % 3);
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
