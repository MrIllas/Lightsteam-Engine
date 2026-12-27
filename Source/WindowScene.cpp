#include "AudioEditor.h"
#include "WindowScene.h"
#include "PrefabEditor.h"
#include "Application.h"
#include "GameTime.h"
#include <stdint.h>

#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "ScriptRuntime.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "FrameBuffer.h"

#include "Camera.h"
#include "CameraAsset.h"
#include "Renderer.h"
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
	std::string picked;
	if (pickScene != app.scene->generation || pickRevision != sceneInstance->selectionRevision)
	{
		display.picking.Cancel();
	}
	else if (display.picking.Poll(picked))
	{
		if (picked.empty()) sceneInstance->UnselectGO();
		else if (auto* object = Scripts::Find(sceneInstance->root, picked))
			sceneInstance->Select(object, pickToggle);
	}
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
		uiTool.Toolbar();
		ImGui::SameLine();
		AudioEditor::Toolbar();
		ImGui::SameLine();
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
	if (uiTool.Draw(*app.ui, *sceneInstance, camInstance->editorCamera, size))
		return;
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
	auto imageItem = ImGui::GetCurrentContext()->LastItemData;
	bool overPreview = PreviewCamera(origin, size);
	ImGui::GetCurrentContext()->LastItemData = imageItem;
	hovered = hovered && !overPreview;
	auto* list = ImGui::GetWindowDrawList();
	ImDrawListSplitter channels;
	channels.Split(list, 2);
	channels.SetCurrentChannel(list, 1);
	const bool overWidget = navigation.Update(camera, origin, windowSize, hovered && !transform.Dragging(), settings.locked);
	channels.SetCurrentChannel(list, 0);
	hovered = hovered && !overWidget;
	if (GameTime::IsStopped() && !overWidget && !overPreview) DropTarget();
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
		if (Graphics::Recording())
		{
			pickScene = app.scene->generation;
			pickRevision = sceneInstance->selectionRevision;
			pickToggle = ImGui::GetIO().KeyCtrl;
			const int width = int(windowSize.x), height = int(windowSize.y);
			const int x = int((mouse.x - origin.x) * width / windowSize.x);
			const int y = int((mouse.y - origin.y) * height / windowSize.y);
			display.picking.Request(x, height - 1 - y);
		}
	}
}

bool WindowScene::PreviewCamera(ImVec2 origin, ImVec2 size)
{
	auto* selected = sceneInstance->GetSelectedGO();
	auto* c = selected ? selected->GetComponent<ComponentCamera>(CAMERA) : nullptr;
	if (!c || size.x < 96 || size.y < 75 || !Graphics::Recording()) return false;
	float2 output(960, 540);
	if (auto* game = camInstance->gameView.renderer) output = game->size;
	if (c->camera.options.mode == CameraOptions::Mode::Texture)
	{
		auto* feed = CameraAsset::Find(c->camera.options.target, RESOURCE_TYPE::RENDER_TEXTURE);
		if (feed && !feed->GetProjectFile().empty())
		{
			auto& data = feed->Settings();
			output = {float(data.at("width").get<int>()), float(data.at("height").get<int>())};
		}
	}
	c->SyncTransform();
	auto area = c->camera.Fit(int(output.x), int(output.y));
	float aspect = float(area.width) / area.height;
	float header = ImGui::GetFrameHeightWithSpacing();
	float width = (std::min)(previewWidth, size.x * .75f);
	float height = (std::min)(width / aspect, size.y * .55f);
	float imageWidth = height * aspect;
	ImVec2 box(width, header + (collapsed ? 0 : height));
	ImVec2 start(origin.x + size.x - width - 12, origin.y + size.y - box.y - 12);
	bool over = ImGui::IsMouseHoveringRect(start, {start.x + box.x, start.y + box.y});
	ImGui::SetCursorScreenPos(start);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_PopupBg));
	if (ImGui::BeginChild("CameraPreview", box, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
	{
		ImGui::SetCursorPos({14, 2});
		if (ImGui::SmallButton(collapsed ? "+" : "-")) collapsed = !collapsed;
		ImGui::SameLine();
		ImGui::Text("%d x %d   %s", area.width, area.height, selected->name.c_str());
		if (!collapsed)
		{
			int w = (std::max)(1, int(imageWidth)), h = (std::max)(1, int(height));
			preview.Resize(w, h);
			Camera view;
			view.CopyView(c->camera);
			view.options.rect = float4(0, 0, 1, 1);
			view.options.aspect = 0;
			RenderScene scene;
			Renderer::Collect(sceneInstance->root, scene);
			preview.Begin();
			Renderer::DrawStack({&view}, w, h, scene);
			preview.End();
			ImGui::SetCursorPos({(width - imageWidth) * .5f, header});
			ImGui::Image(Graphics::UiTexture(preview.GetTexture()), {imageWidth, height}, {0, 1}, {1, 0});
			ImGui::SetCursorPos({0, 0});
			ImGui::InvisibleButton("Resize", {12, 12});
			auto color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
			ImGui::GetWindowDrawList()->AddTriangleFilled({start.x + 2, start.y + 2},
				{start.x + 11, start.y + 2}, {start.x + 2, start.y + 11}, color);
			if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
			if (ImGui::IsItemActive()) previewWidth = std::clamp(width - ImGui::GetIO().MouseDelta.x, 96.f, (std::max)(96.f, size.x * .75f));
		}
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();
	return over;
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
			auto origin = ImGui::GetItemRectMin();
			auto mouse = ImGui::GetMousePos();
			auto ray = camInstance->editorCamera.ScreenPointToRay({2.f * (mouse.x - origin.x) / windowSize.x - 1.f,
				1.f - 2.f * (mouse.y - origin.y) / windowSize.y});
			auto point = ray.a + (ray.b - ray.a).Normalized() * 5.f;
			AudioEditor::Drop(sceneInstance->root, static_cast<const char*>(payload->Data), &point.x);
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
