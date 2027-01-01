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
#include "WindowHierarchy.h"
#include "WindowCodeEditor.h"

#include "Camera.h"
#include "CameraAsset.h"
#include "Renderer.h"
#include "GameObject.h"
#include "ComponentTransform.h"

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
	name = "Scene Editor";
	windowSize = {0, 0};

	camInstance = CameraProperties::Instance();
	sceneInstance = SceneProperties::Instance();
	editorInstance = EditorProperties::Instance();
	resourceInstance = ResourceProperties::Instance();
}

WindowScene::~WindowScene()
{
	Renderer* renderer = camInstance->editorCamera.renderer;
	if (renderer && renderer->overlay == &display)
		renderer->overlay = nullptr;
	if (app.SaveOnExit())
		settings.Save();
}

bool WindowScene::Backdrop() const
{
	return true;
}

void WindowScene::Start()
{
	Camera& camera = camInstance->editorCamera;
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
	settings.RefreshScripts();
	if (BeginEditorBackdrop(name.c_str(), area))
	{
		RenderSpace();
	}
	ImGui::End();
}

bool WindowScene::Manipulating() const
{
	return transform.Dragging() || uiTool.Dragging() || selection.Pressed();
}

ImRect WindowScene::SelectionBounds(const std::vector<GameObject*>& objects) const
{
	ImRect result(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
	if (objects.empty())
		return result;
	if (GameTime::IsStopped() && uiTool.Active())
	{
		if (uiTool.selectionMax.x > uiTool.selectionMin.x)
			result = ImRect(uiTool.selectionMin, uiTool.selectionMax);
		return result;
	}

	// Use the same projection as the gizmos drawn in this frame, including orthographic cameras.
	for (GameObject* object : objects)
	{
		float2 point;
		ComponentTransform* pose = object->GetComponent<ComponentTransform>(TRANSFORM);
		if (pose && Gizmos::Detail::Project(pose->GetWorldMatrix().Transposed().TranslatePart(), point))
		{
			const float radius = 6 * ImGui::GetFontSize();
			result.Add(ImRect(point.x - radius, point.y - radius, point.x + radius, point.y + radius));
		}
		const ImRect bounds = SceneSelection::MeshBounds(*object);
		if (!bounds.IsInverted())
			result.Add(bounds);
	}
	return result;
}

void WindowScene::Deactivate()
{
	find.Close();
	editorInstance->referencePick.Cancel();
	display.picking.Cancel();
	selection = {};
	navigation = {};
	transform = {};
	if (!app.scene->Playing())
		livePreview = {};
	UpdateDragPause();
}

void WindowScene::UpdateDragPause()
{
	// Only release a pause acquired by this drag. A manual pause must survive it.
	if (transform.Dragging() && app.scene->Playing())
	{
		if (!GameTime::IsPaused())
			pausedByDrag = ScriptUI::SetControl(Authoring::Control::Pause);
	}
	else if (pausedByDrag)
	{
		pausedByDrag = false;
		if (app.scene->Playing() && GameTime::IsPaused())
			ScriptUI::SetControl(Authoring::Control::Resume);
	}
}

void WindowScene::RenderSpace()
{
	const ImVec2 size = ImGui::GetContentRegionAvail();
	if (size.x < 1 || size.y < 1)
		return;
	bool input = !app.editor || !app.editor->SceneInputBlocked();
	Inspector::ReferencePick& reference = editorInstance->referencePick;
	const bool picking = reference.Active();
	if (input && (picking || ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) && !ImGui::GetIO().WantTextInput && !Manipulating() &&
		!ImGui::IsAnyMouseDown() && !ImGui::GetDragDropPayload() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) &&
		(ImGui::IsKeyChordPressed(ImGuiKey_Slash) || ImGui::IsKeyChordPressed(ImGuiKey_GraveAccent)))
	{
		find.Open();
	}
	Camera& camera = camInstance->editorCamera;
	const ImVec2 start = ImGui::GetCursorScreenPos();
	const bool overTools = toolbar.Draw(settings, *sceneInstance, *camera.renderer, uiTool, find, input);
	if (app.editor && find.Draw(*app.editor, settings, input))
		input = false;
	const bool rename = input && !picking && !ImGui::IsAnyMouseDown() && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_2);
	ImGui::SetCursorScreenPos(start);
	if (GameTime::IsStopped() && uiTool.Draw(*app.ui, *sceneInstance, camera, size, input && !overTools, settings))
	{
		if (!picking && input && !overTools && app.editor && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
			sceneInstance->GetSelectedGO())
			app.editor->ShowInspector();
		if (rename)
			SelectionActions(input, true);
		return;
	}
	if (!reference.locate.empty())
	{
		if (GameObject* object = Scripts::Find(sceneInstance->root, reference.locate))
			EditorHierarchy::FocusObjects({object});
		reference.locate.clear();
	}
	if (input && !picking)
		selection.Poll(display.picking, app.scene->generation);
	else
	{
		display.picking.Cancel();
		selection = {};
	}
	// Keep the free aspect even after another view has replaced the lens.
	windowSize = size;
	camera.ResizeTarget({size.x, size.y});

	ImTextureID texID = (ImTextureID)(intptr_t)camInstance->editorCamera.renderer->GetUiTexture();
	ImGui::Image(texID, windowSize, ImVec2(0, 1), ImVec2(1, 0));
	ImVec2 origin = ImGui::GetItemRectMin();
	origin.x += ImGui::GetStyle().ImageBorderSize;
	origin.y += ImGui::GetStyle().ImageBorderSize;
	camera.drawMode = settings.mode;
	camera.renderer->scenePost = settings.effects;
	camera.renderer->hiddenEffects = settings.hiddenEffects;
	camera.renderer->overlay = &display;
	bool hovered = input && !overTools && ImGui::IsItemHovered();
	const ImGuiLastItemData imageItem = ImGui::GetCurrentContext()->LastItemData;
	bool overPreview = PreviewCamera(origin, {size.x, size.y - taskListHeight});
	ImGui::GetCurrentContext()->LastItemData = imageItem;
	hovered = hovered && !overPreview;
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImDrawListSplitter channels;
	channels.Split(list, 2);
	channels.SetCurrentChannel(list, 1);
	const float toolsBottom = start.y + SceneToolbar::Height();
	const ImVec2 navigationSize(windowSize.x, windowSize.y - (toolsBottom - origin.y));
	const bool overWidget = navigation.Update(
		camera, {origin.x, toolsBottom}, navigationSize, hovered && !transform.Dragging() && !selection.Pressed(), settings.locked);
	channels.SetCurrentChannel(list, 0);
	hovered = hovered && !overWidget;
	if (input && GameTime::IsStopped() && !overTools && !overWidget && !overPreview)
		DropTarget();
	if (hovered && !picking && !transform.Dragging() && !selection.Pressed())
	{
		Controls();
		const float previousSpeed = settings.flySpeed;
		app.camera->SceneCameraInput(settings.locked, settings.flySpeed);
		if (settings.flySpeed != previousSpeed)
			showFlySpeedUntil = ImGui::GetTime() + 1.0;
		if (ImGui::GetTime() < showFlySpeedUntil)
			ImGui::SetTooltip("Fly speed  %.2f units/s", settings.flySpeed);
	}

	const bool inspect = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
	Gizmos::Begin(camera, {origin.x, origin.y}, {size.x, size.y}, hovered && !selection.Pressed(), false, !input || inspect || picking);
	Gizmos::Detail::view.snaps = settings.Snapping();
	GameObject* icon = gizmos.Draw(app, settings);
	if (!picking)
		transform.Draw(settings, app.scene->generation);
	SceneSelection::References(gizmos, icon, hovered);
	UpdateDragPause();
	Gizmos::End();
	channels.Merge(list);
	if (picking)
		return;

	const bool context = ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseReleased(ImGuiMouseButton_Right);
	selection.Draw(
		display.picking, gizmos, icon, origin, windowSize, hovered && (context || !Gizmos::CapturesMouse()) && !transform.Dragging());
	SelectionActions(input, (hovered && !context) || rename);
}

void WindowScene::SelectionActions(bool input, bool shortcuts)
{
	const SceneSelection::Action action = selection.TakeAction();
	if (!app.editor)
		return;
	if (input && action == SceneSelection::Action::Inspect && sceneInstance->GetSelectedGO())
		app.editor->ShowInspector();
	if (input && action == SceneSelection::Action::Context)
		ImGui::OpenPopup("Scene actions");
	if (ImGui::BeginPopup("Scene actions"))
	{
		app.editor->Hierarchy().SceneActions(*app.editor, true);
		ImGui::EndPopup();
	}
	else if (shortcuts && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !Manipulating() && !ImGui::GetIO().WantTextInput &&
		!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && !ImGui::GetDragDropPayload() &&
		(ImGui::GetIO().KeyCtrl || ImGui::IsKeyPressed(ImGuiKey_Delete, false)))
	{
		app.editor->Hierarchy().SceneActions(*app.editor, false);
	}
}

ComponentCamera* WindowScene::PreviewTarget(CameraPreview& state)
{
	if (state.pinned)
	{
		// Play and scene reloads can create new camera instances with the same saved IDs.
		if (state.generation == app.scene->generation)
		{
			for (ComponentCamera* camera : camInstance->gameCameras)
			{
				if (camera->token == state.pinned)
					return camera;
			}
		}
		state.pinned = 0;
	}
	GameObject* selected = sceneInstance->GetSelectedGO();
	return selected ? selected->GetComponent<ComponentCamera>(CAMERA) : nullptr;
}

bool WindowScene::PreviewCamera(ImVec2 origin, ImVec2 size)
{
	WindowScene::CameraPreview& state = app.scene->Playing() ? livePreview : editPreview;
	ComponentCamera* c = PreviewTarget(state);
	if (!c || size.x < 96 || size.y < 75 || !Graphics::Recording())
		return false;
	float2 output(gameResolution.x, gameResolution.y);
	if (c->camera.options.mode == CameraOptions::Mode::Texture)
	{
		CameraAsset* feed = CameraAsset::Find(c->camera.options.target, RESOURCE_TYPE::RENDER_TEXTURE);
		if (feed && !feed->GetProjectFile().empty())
		{
			const nlohmann::ordered_json& data = feed->Settings();
			output = {float(data.at("width").get<int>()), float(data.at("height").get<int>())};
		}
	}
	c->SyncTransform();
	CameraRect area = c->camera.Fit(int(output.x), int(output.y));
	float aspect = float(area.width) / area.height;
	float header = ImGui::GetFrameHeightWithSpacing();
	float width = (std::min)(state.width, size.x * .75f);
	float height = (std::min)(width / aspect, size.y * .55f);
	float imageWidth = height * aspect;
	ImVec2 box(width, header + (state.collapsed ? 0 : height));
	ImVec2 start(origin.x + size.x - width - 12, origin.y + size.y - box.y - 12);
	bool over = ImGui::IsMouseHoveringRect(start, {start.x + box.x, start.y + box.y});
	ImGui::SetCursorScreenPos(start);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_PopupBg));
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
	if (app.editor && app.editor->SceneInputBlocked())
		flags |= ImGuiWindowFlags_NoInputs;
	if (ImGui::BeginChild("CameraPreview", box, 0, flags))
	{
		ImGui::SetCursorPos({14, 2});
		ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, 2.f);
		if (ImGui::SmallButton(state.collapsed ? "+" : "-"))
			state.collapsed = !state.collapsed;
		ImGui::SameLine(0, 3);
		const bool pinned = state.pinned != 0;
		if (ImGui::SmallButton(pinned ? "Unpin" : "Pin"))
		{
			state.pinned = pinned ? 0 : c->token;
			state.generation = app.scene->generation;
		}
		ImGui::SetItemTooltip(pinned ? "Follow the selected camera" : "Keep this camera in view while editing other nodes");
		ImGui::PopStyleVar();
		ImGui::SameLine();
		ImGui::Text("%s   %d x %d", c->owner->name.c_str(), area.width, area.height);
		ImGui::SetItemTooltip("%s   %d x %d", c->owner->name.c_str(), area.width, area.height);
		if (!state.collapsed)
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
			ImU32 color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
			ImGui::GetWindowDrawList()->AddTriangleFilled(
				{start.x + 2, start.y + 2}, {start.x + 11, start.y + 2}, {start.x + 2, start.y + 11}, color);
			if (ImGui::IsItemHovered() || ImGui::IsItemActive())
				ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
			if (ImGui::IsItemActive())
			{
				over = true;
				state.width = std::clamp(width - ImGui::GetIO().MouseDelta.x, 96.f, (std::max)(96.f, size.x * .75f));
			}
		}
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();
	return over;
}

void WindowScene::Controls()
{
	ImGuiIO& io = ImGui::GetIO();
	if (io.WantTextInput || io.KeyCtrl || io.KeyAlt || io.KeySuper || io.MouseDown[1] || io.MouseDown[0])
		return;
	if (ImGui::IsKeyPressed(ImGuiKey_W, false))
		settings.operation = ImGuizmo::TRANSLATE;
	if (ImGui::IsKeyPressed(ImGuiKey_E, false))
		settings.operation = ImGuizmo::ROTATE;
	if (ImGui::IsKeyPressed(ImGuiKey_R, false))
		settings.operation = ImGuizmo::SCALE;
	if (!io.KeyShift)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
			settings.center = !settings.center;
		if (ImGui::IsKeyPressed(ImGuiKey_X, false))
			settings.space = SceneSpace((int(settings.space) + 1) % 3);
	}
}

void WindowScene::DropTarget()
{
	const ImGuiPayload* source = ImGui::GetDragDropPayload();
	if (!source || !source->IsDataType("ContentBrowserItem") || app.scene->Playing())
		return;
	GameObject* parent = sceneInstance->root;
	if (app.scene->editingPrefab && parent->children.size() == 1)
		parent = parent->children.front();
	if (editorInstance->hierarchy.Locked(parent) || editorInstance->hierarchy.Hidden(parent))
		return;
	const char* id = static_cast<const char*>(source->Data);
	Resource* asset = resourceInstance->Find<Resource>(id);
	if (!asset)
		return;
	ResourceModel* model = dynamic_cast<ResourceModel*>(asset);
	const bool prefab = asset->GetType() == RESOURCE_TYPE::PREFAB;
	if (!model && !prefab && asset->GetType() != RESOURCE_TYPE::AUDIO_CLIP)
		return;
	if (!ImGui::BeginDragDropTarget())
		return;
	const int flags = ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
	if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem", flags))
	{
		const ImVec2 origin = ImGui::GetItemRectMin();
		const ImVec2 mouse = ImGui::GetMousePos();
		const float border = ImGui::GetStyle().ImageBorderSize;
		Camera& camera = camInstance->editorCamera;
		const LineSegment ray = camera.ScreenPointToRay(
			{2.f * (mouse.x - origin.x - border) / windowSize.x - 1.f, 1.f - 2.f * (mouse.y - origin.y - border) / windowSize.y});
		if (model || prefab)
		{
			const ScenePlacement placement = ScenePlacement::Trace(*sceneInstance->root, camera, settings.grid, ray);
			if (!payload->IsDelivery())
				placement.Preview(camera);
			else if (prefab)
			{
				PrefabEditor::Drop(id, parent, {}, [placement](GameObject& object)
				{
					placement.Apply(object);
				});
			}
			else
			{
				const std::string path = model->GetAssetsFile();
				const Primitives::Shape* primitive = std::ranges::find_if(Primitives::shapes, [&](const Primitives::Shape& shape)
				{
					return path == std::string(Primitives::folder) + "/" + shape.file;
				});
				if (primitive != std::end(Primitives::shapes))
				{
					if (GameObject* object = Primitives::Place(*primitive, parent))
						placement.Apply(*object);
				}
				else if (GameObject* go = MeshImporter::ImportFromProject(model))
				{
					parent->AddChildren(go);
					placement.Apply(*go);
					sceneInstance->Select(go, false);
				}
			}
		}
		else if (payload->IsDelivery())
		{
			const float3 point = ray.a + (ray.b - ray.a).Normalized() * 5.f;
			AudioEditor::Drop(parent, id, &point.x);
		}
	}
	ImGui::EndDragDropTarget();
}
