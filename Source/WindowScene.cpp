#include "AudioEditor.h"
#include "WindowScene.h"
#include "ScenePlacement.h"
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
#include <cmath>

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
	selection.Poll(display.picking, app.scene->generation);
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
		toolbar.Draw(settings, *sceneInstance, *camInstance->editorCamera.renderer);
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
	// ImGui lays out the panel in points. Render and pick at the host viewport's
	// pixel density, even when a detached panel changes monitors without resizing.
	windowSize = size;
	auto& camera = camInstance->editorCamera;
	const auto scale = ImGui::GetWindowViewport()->FramebufferScale;
	const ImVec2 pixels(std::round(size.x * scale.x), std::round(size.y * scale.y));
	if (pixels.x < 1 || pixels.y < 1) return;
	if (pixels.x != camera.renderer->size.x || pixels.y != camera.renderer->size.y)
	{
		camera.ResizeTarget({pixels.x, pixels.y});
	}
	display.pixelScale = scale.y;

	ImTextureID texID = (ImTextureID)(intptr_t)camera.renderer->GetFrameBufffer()->GetTextureBuffer();
	ImGui::Image(texID, windowSize, ImVec2(0, 1), ImVec2(1, 0));
	ImVec2 origin = ImGui::GetItemRectMin();
	origin.x += ImGui::GetStyle().ImageBorderSize;
	origin.y += ImGui::GetStyle().ImageBorderSize;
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
	const bool overWidget = navigation.Update(camera, origin, windowSize, hovered && !transform.Dragging() && !selection.Pressed(), settings.locked);
	channels.SetCurrentChannel(list, 0);
	hovered = hovered && !overWidget;
	if (GameTime::IsStopped() && !overWidget && !overPreview) DropTarget();
	if (hovered && !transform.Dragging() && !selection.Pressed())
	{
		Controls();
		const float previousSpeed = settings.flySpeed;
		app.camera->SceneCameraInput(settings.locked, settings.flySpeed);
		if (settings.flySpeed != previousSpeed) showFlySpeedUntil = ImGui::GetTime() + 1.0;
		if (ImGui::GetTime() < showFlySpeedUntil) ImGui::SetTooltip("Fly speed  %.2f units/s", settings.flySpeed);
	}

	Gizmos::Begin(camera, {origin.x, origin.y}, {size.x, size.y}, hovered && !selection.Pressed());
	Gizmos::Detail::view.snaps = settings.Snapping();
	auto* icon = gizmos.Draw(app, settings);
	if (GameTime::IsStopped()) transform.Draw(settings, app.scene->generation);
	Gizmos::End();
	channels.Merge(list);

	selection.Draw(display.picking, gizmos, icon, origin, windowSize, pixels,
		hovered && !Gizmos::CapturesMouse() && !transform.Dragging());
}

ComponentCamera* WindowScene::PreviewTarget()
{
	if (pinnedCamera)
	{
		// Play and scene reloads can create new camera instances with the same saved IDs.
		if (previewScene == app.scene->generation)
		{
			for (auto* camera : camInstance->gameCameras)
			{
				if (camera->token == pinnedCamera) return camera;
			}
		}
		pinnedCamera = 0;
	}
	auto* selected = sceneInstance->GetSelectedGO();
	return selected ? selected->GetComponent<ComponentCamera>(CAMERA) : nullptr;
}

bool WindowScene::PreviewCamera(ImVec2 origin, ImVec2 size)
{
	auto* c = PreviewTarget();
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
		ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, 2.f);
		if (ImGui::SmallButton(collapsed ? "+" : "-")) collapsed = !collapsed;
		ImGui::SameLine(0, 3);
		const bool pinned = pinnedCamera != 0;
		if (ImGui::SmallButton(pinned ? "Unpin" : "Pin"))
		{
			pinnedCamera = pinned ? 0 : c->token;
			previewScene = app.scene->generation;
		}
		ImGui::SetItemTooltip(pinned ? "Follow the selected camera" : "Keep this camera in view while editing other objects");
		ImGui::PopStyleVar();
		ImGui::SameLine();
		ImGui::Text("%s   %d x %d", c->owner->name.c_str(), area.width, area.height);
		ImGui::SetItemTooltip("%s   %d x %d", c->owner->name.c_str(), area.width, area.height);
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
			if (ImGui::IsItemActive())
			{
				over = true;
				previewWidth = std::clamp(width - ImGui::GetIO().MouseDelta.x, 96.f, (std::max)(96.f, size.x * .75f));
			}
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
	auto* source = ImGui::GetDragDropPayload();
	if (!source || !source->IsDataType("ContentBrowserItem") || app.scene->Playing()) return;
	auto* parent = sceneInstance->root;
	if (app.scene->editingPrefab && parent->children.size() == 1) parent = parent->children.front();
	if (editorInstance->hierarchy.Locked(parent) || editorInstance->hierarchy.Hidden(parent)) return;
	const auto* id = static_cast<const char*>(source->Data);
	auto* asset = resourceInstance->Find<Resource>(id);
	if (!asset) return;
	auto* model = dynamic_cast<ResourceModel*>(asset);
	const bool prefab = asset->GetType() == RESOURCE_TYPE::PREFAB;
	if (!model && !prefab && asset->GetType() != RESOURCE_TYPE::AUDIO_CLIP) return;
	if (!ImGui::BeginDragDropTarget()) return;
	const auto flags = ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
	if (const auto* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem", flags))
	{
		const auto origin = ImGui::GetItemRectMin();
		const auto mouse = ImGui::GetMousePos();
		const float border = ImGui::GetStyle().ImageBorderSize;
		auto& camera = camInstance->editorCamera;
		const auto ray = camera.ScreenPointToRay({2.f * (mouse.x - origin.x - border) / windowSize.x - 1.f,
			1.f - 2.f * (mouse.y - origin.y - border) / windowSize.y});
		if (model || prefab)
		{
			const auto placement = ScenePlacement::Trace(*sceneInstance->root, camera, settings.grid, ray);
			if (!payload->IsDelivery()) placement.Preview(camera);
			else if (prefab)
			{
				PrefabEditor::Drop(id, parent, {}, [placement](GameObject& object) { placement.Apply(object); });
			}
			else
			{
				const auto path = model->GetAssetsFile();
				const auto* primitive = std::ranges::find_if(Primitives::shapes, [&](const auto& shape)
				{
					return path == std::string(Primitives::folder) + "/" + shape.file;
				});
				if (primitive != std::end(Primitives::shapes))
				{
					if (auto* object = Primitives::Place(*primitive, parent)) placement.Apply(*object);
				}
				else if (auto* go = MeshImporter::ImportFromProject(model))
				{
					parent->AddChildren(go);
					placement.Apply(*go);
					sceneInstance->Select(go, false);
				}
			}
		}
		else if (payload->IsDelivery())
		{
			const auto point = ray.a + (ray.b - ray.a).Normalized() * 5.f;
			AudioEditor::Drop(parent, id, &point.x);
		}
	}
	ImGui::EndDragDropTarget();
}
