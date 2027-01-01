#include "SceneToolbar.h"
#include "NumberField.h"
#include "SceneFind.h"
#include "AudioEditor.h"
#include "GameTime.h"
#include "ModuleAudio.h"
#include "Renderer.h"
#include "CameraAsset.h"
#include "PostProfile.h"
#include "ModuleEditor.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "GameObject.h"
#include "ComponentTransform.h"
#include "Tools/MathGeoLibUtilities.h"
#include "UIEditor.h"
#include "ImGuizmo/ImGuizmo.h"
#include <algorithm>
#include <array>

namespace
{
	const char* spaces[] = {"Local", "Global", "Grid"};
	const char* spaceIcons[] = {"Hierarchy.cube", "Scene.world", "Scene.grid-4x4"};
	const char* planeNames[] = {"XZ", "XY", "YZ"};
	const char* states[] = {"Off", "Selected", "Always"};
	constexpr float margin = 8.f;
	constexpr float inset = 2.f;
	constexpr float gap = 6.f;

	const char* ModeIcon(DrawMode mode)
	{
		switch (mode)
		{
			case DrawMode::Wireframe:
				return "Scene.view-360";
			case DrawMode::ShadedWireframe:
				return "Scene.sphere";
			case DrawMode::Unlit:
				return "Scene.circle-filled";
			default:
				return "Scene.circle-half";
		}
	}

	float ArrowWidth()
	{
		return ImGui::GetFontSize() + 4;
	}

	float Width(const char* label = nullptr, bool arrow = false)
	{
		float width = ImGui::GetFrameHeight() + 6;
		if (label)
			width += ImGui::CalcTextSize(label).x + 3;
		if (arrow)
			width += ImGui::GetFontSize() - 2;
		return width;
	}

	bool Tool(const char* id, const char* icon, const char* tip, bool active = false, const char* label = nullptr, bool arrow = false)
	{
		const float height = ImGui::GetFrameHeight();
		const float size = ImGui::GetFontSize();
		const float width = icon ? Width(label, arrow) : ArrowWidth();
		const bool pressed = ImGui::InvisibleButton(id, {width, height}, ImGuiButtonFlags_EnableNav);
		const bool hovered = ImGui::IsItemHovered();
		const bool held = ImGui::IsItemActive();
		const ImVec2 pos = ImGui::GetItemRectMin();
		const ImVec2 end = ImGui::GetItemRectMax();
		ImDrawList* list = ImGui::GetWindowDrawList();
		if (active || hovered || held)
		{
			const ImU32 fill = ImGui::GetColorU32(active || held ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered);
			list->AddRectFilled(pos, end, fill, height * .5f);
		}
		if (hovered)
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		ImGui::SetItemTooltip("%s", tip);
		const ImU32 tint = ImGui::GetColorU32(ImGuiCol_Text, active || hovered ? 1.f : .92f);
		float y = pos.y + (height - size) * .5f;
		float x = pos.x + (Width() - size) * .5f;
		if (icon)
		{
			if (ImTextureID image = ImGui::GetLabelIcon(icon))
			{
				list->AddImage(image, {x, y}, {x + size, y + size}, {0, 0}, {1, 1}, tint);
			}
			if (label)
				list->AddText({x + size + 4, y}, tint, label);
		}
		if (arrow)
		{
			x = end.x - (icon ? size * .72f : width * .55f);
			y = pos.y + height * .5f;
			const float r = size * .22f;
			list->AddTriangleFilled({x - r, y - r / 2}, {x + r, y - r / 2}, {x, y + r / 2}, tint);
		}
		return pressed;
	}

	bool Dropdown(const char* popup)
	{
		ImVec2 bottom = ImGui::GetItemRectMax();
		bottom.y += inset + 3;
		const ImGuiViewport* viewport = ImGui::GetWindowViewport();
		bool right = bottom.x > viewport->GetCenter().x;
		if (!right)
			bottom.x = ImGui::GetItemRectMin().x;
		ImGui::SetNextWindowPos(bottom, ImGuiCond_Appearing, {right ? 1.f : 0.f, 0.f});
		return ImGui::BeginPopup(popup);
	}

	void Arrow(const char* popup)
	{
		ImGui::SameLine(0, 1);
		if (Tool("##options", nullptr, popup, false, nullptr, true))
			ImGui::OpenPopup(popup);
	}

	void Value(const char* name, float& value, float maximum)
	{
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
		ImGui::DragNumber(name, &value, .01f, .001f, maximum, "", ImGuiSliderFlags_AlwaysClamp);
		if (!std::isfinite(value) || value <= 0)
			value = .001f;
	}

	void IconToggle(const char* icon, bool& value)
	{
		float size = ImGui::GetFontSize();
		ImVec4 tint = ImGui::GetStyleColorVec4(value ? ImGuiCol_Text : ImGuiCol_TextDisabled);
		if (ImGui::ImageButton("##icon", ImGui::GetLabelIcon(icon), {size, size}, {0, 0}, {1, 1}, {}, tint))
			value = !value;
		ImGui::SetItemTooltip(value ? "Hide icon" : "Show icon");
	}
}

void SceneToolbar::Grid(SceneSettings& settings, SceneProperties& scene)
{
	SceneGrid& grid = settings.grid;
	int plane = int(grid.plane);
	ImGui::SetNextItemWidth(100);
	if (ImGui::Combo("Plane", &plane, planeNames, 3))
		grid.plane = ScenePlane(plane);
	Value("Cell size", grid.size, 100000.f);
	ImGui::SliderNumber("Opacity", &grid.opacity, 0.f, 1.f);
	ImGui::Checkbox("Draw on top of meshes", &grid.drawOnTop);
	ImGui::DragNumbers("Position", grid.position.ptr(), 3, .05f);
	ImGui::DragFloat3("Rotation", grid.angles.ptr(), .5f, 0, 0, "%.1f");
	GameObject* selected = scene.GetSelectedGO();
	ComponentTransform* transform = selected ? selected->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
	ImGui::BeginDisabled(!transform);
	if (ImGui::Button("Align to selected") && transform)
	{
		grid.position = transform->GetWorldMatrix().Transposed().TranslatePart();
		grid.angles = MathGeoLibUtilities::ToEulerDegrees(transform->GetWorldRotation());
	}
	ImGui::EndDisabled();
	if (ImGui::Button("Reset to world"))
	{
		grid.position = grid.angles = float3::zero;
		grid.plane = ScenePlane::XZ;
	}
	ImGui::SameLine();
	if (ImGui::Button("Reset all"))
		grid = {};
}

void SceneToolbar::Snaps(Gizmos::SnapSettings& snaps)
{
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
	int mode = snaps.absolute ? 1 : 0;
	if (ImGui::Combo("Movement", &mode, "Incremental\0Absolute\0"))
		snaps.absolute = mode == 1;
	Value("Move (units)", snaps.distance, 100000.f);
	Value("Rotate (degrees)", snaps.angle, 360.f);
	Value("Scale", snaps.amount, 10000.f);
	if (snaps.absolute)
	{
		ImGui::TextDisabled("Absolute uses grid cells.");
		ImGui::TextDisabled("Local uses the move step.");
	}
	if (ImGui::Button("Reset defaults"))
		snaps = {};
}

void SceneToolbar::Layers(SceneSettings& settings)
{
	float unit = ImGui::GetFontSize();
	ImGui::SeparatorText("General");
	ImGui::Checkbox("3D Icons", &settings.icons3D);
	ImGui::SameLine(unit * 10);
	ImGui::SetNextItemWidth(unit * 10);
	ImGui::SliderNumber("##Icon size", &settings.iconSize, .1f, 4.f, "x");
	ImGui::SetItemTooltip("Icon size");
	ImGui::Checkbox("Spatial icons", &settings.spatialIcons);
	ImGui::SetItemTooltip("Show markers for spatial nodes without a visible mesh or a type icon");
	ImGui::Checkbox("Fade Gizmos", &settings.fade);
	ImGui::SameLine(unit * 10);
	ImGui::SetNextItemWidth(unit * 10);
	ImGui::SliderFloat("##Fade size", &settings.fadeSize, 1.f, 64.f, "%.0f px");
	ImGui::SetItemTooltip("Fade small gizmos below this screen size");
	ImGui::Checkbox("Selection Outline", &settings.outline);
	ImGui::Checkbox("Selection Wire", &settings.selectionWire);
	ImGui::Checkbox("Debug Lines and Rays", &settings.debugLines);
	ImGui::Checkbox("Vertex Normals", &settings.vertexNormals);
	ImGui::SameLine();
	ImGui::Checkbox("Face Normals", &settings.faceNormals);
	ImGui::Separator();
	ImGui::SetNextItemWidth(-1);
	if (ImGui::InputTextWithHint("##Filter", "Search components and scripts", filter.InputBuf, sizeof(filter.InputBuf)))
	{
		filter.Build();
	}
	ImGui::SetItemTooltip("Search components and scripts");
	if (!ImGui::BeginTable("##Components", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
			{unit * 22, (std::min)(unit * 17, ImGui::GetIO().DisplaySize.y * .38f)}))
		return;
	ImGui::TableSetupColumn("Component", ImGuiTableColumnFlags_WidthStretch);
	ImGui::TableSetupColumn("Icon", ImGuiTableColumnFlags_WidthFixed, unit * 2.4f);
	ImGui::TableSetupColumn("Gizmo", ImGuiTableColumnFlags_WidthFixed, unit * 6.7f);
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableHeadersRow();
	for (std::pair<const std::string, SceneLayer>& nameEntry : settings.layers)
	{
		const std::string& name = nameEntry.first;
		SceneLayer& layer = nameEntry.second;
		if (!filter.PassFilter(layer.label))
			continue;
		ImGui::PushID(name.c_str());
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(layer.label);
		ImGui::TableNextColumn();
		IconToggle(layer.icon, layer.showIcon);
		ImGui::TableNextColumn();
		int index = int(layer.visibility);
		ImGui::SetNextItemWidth(-1);
		if (ImGui::Combo("##State", &index, states, 3))
			layer.visibility = SceneVisibility(index);
		ImGui::PopID();
	}
	bool firstScript = true;
	for (std::pair<const std::string, SceneSettings::ScriptLayer>& nameEntry : settings.scripts)
	{
		const std::string& name = nameEntry.first;
		SceneSettings::ScriptLayer& script = nameEntry.second;
		if ((!script.draws && script.icon.empty()) || !filter.PassFilter(name.c_str()))
			continue;
		if (firstScript)
		{
			ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
			ImGui::TableNextColumn();
			ImGui::TextUnformatted("Scripts");
			ImGui::TableNextRow();
			firstScript = false;
		}
		ImGui::PushID(&script);
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(name.c_str());
		ImGui::SetItemTooltip("Script: %s", name.c_str());
		ImGui::TableNextColumn();
		if (!script.icon.empty())
			IconToggle("Hierarchy.file-code", script.showIcon);
		ImGui::TableNextColumn();
		if (script.draws)
			ImGui::Checkbox("##Visible", &script.visible);
		ImGui::PopID();
	}
	ImGui::EndTable();
}

void SceneToolbar::Effects(SceneSettings& settings, const GameObject& root)
{
	ImGui::Checkbox("All effects", &settings.effects);
	ImGui::SetItemTooltip("Only the Scene view changes. The Game keeps every effect.");
	if (settings.mode != DrawMode::Shaded)
		ImGui::TextDisabled("Effects appear in the Shaded draw mode.");
	ImGui::Separator();
	CameraAsset* asset = PostProfile::Find(root);
	bool any = false;
	const auto toggle = [&settings, &any](const char* label, const std::string& id)
	{
		any = true;
		bool shown = !settings.hiddenEffects.contains(id);
		ImGui::PushID(id.c_str());
		if (ImGui::Checkbox(label, &shown))
		{
			if (shown)
				settings.hiddenEffects.erase(id);
			else
				settings.hiddenEffects.insert(id);
		}
		ImGui::PopID();
	};
	ImGui::BeginDisabled(!settings.effects);
	if (asset && asset->problem.empty())
	{
		const nlohmann::ordered_json& data = asset->Settings();
		for (const PostEffect& effect : PostEffects::All())
			if (data.at("effects").contains(effect.name) && data.at("effects").at(effect.name).at("enabled"))
				toggle(effect.label, effect.name);
		for (const nlohmann::ordered_json& entry : data.at("materials"))
		{
			const std::string id = entry.at("material").get<std::string>();
			Resource* material = ResourceProperties::Instance()->Find<Resource>(id.c_str());
			if (material && entry.at("enabled"))
				toggle(material->GetName().c_str(), id);
		}
	}
	ImGui::EndDisabled();
	if (!any)
		ImGui::TextDisabled("This scene has no active effects.");
	ImGui::Separator();
	if (ImGui::MenuItem("Open Post-Processing"))
		EditorProperties::Instance()->openPostProcessing();
}

float SceneToolbar::Group::Measure(bool withLabels) const
{
	const bool dropdown = section == Section::Handles || section == Section::Mode || section == Section::Effects;
	float width = 2 * inset + buttons - 1;
	for (int i = 0; i < buttons; ++i)
	{
		width += Width(withLabels ? labels[i] : nullptr, dropdown);
	}
	if (section == Section::Grid || section == Section::Gizmos || section == Section::Snap)
	{
		width += ArrowWidth() + 1;
	}
	return width;
}

void SceneToolbar::DrawGroup(
	const Group& group, bool expanded, SceneSettings& settings, SceneProperties& scene, Renderer& renderer, UIEditor::SceneTool& canvas)
{
	ImGui::PushID(group.name);
	const char* label = expanded ? group.labels[0] : nullptr;
	int& op = settings.operation;
	switch (group.section)
	{
		case Section::Canvas:
			if (Tool("##Canvas", canvas.Active() ? "Hierarchy.cube" : "Hierarchy.square-dashed",
					canvas.Active() ? "Return to the 3D Scene" : "2D / Rect", false, label))
			{
				canvas.Toggle();
			}
			break;
		case Section::Rect:
			if (Tool("##SnapRect", "Scene.ruler-measure", "Snap Canvas edges and centers", canvas.snap, label))
				canvas.snap = !canvas.snap;
			ImGui::SameLine(0, 1);
			if (Tool("##Isolate", "Hierarchy.eye", "Show only the selected Canvas", canvas.isolate, expanded ? group.labels[1] : nullptr))
				canvas.isolate = !canvas.isolate;
			break;
		case Section::Audio:
			if (Tool(
					"##Audio", "Vault.Music", "Preview audio from the Scene camera (Play On Awake)", AudioEditor::Engine().scenePreview, label))
				AudioEditor::ToggleScenePreview();
			break;
		case Section::Transform:
			if (Tool("##Move", "Scene.arrows-move", "Move (W)", op == ImGuizmo::TRANSLATE))
				op = ImGuizmo::TRANSLATE;
			ImGui::SameLine(0, 1);
			if (Tool("##Rotate", "Scene.rotate", "Rotate (E)", op == ImGuizmo::ROTATE))
				op = ImGuizmo::ROTATE;
			ImGui::SameLine(0, 1);
			if (Tool("##Scale", "Scene.resize", "Scale (R)", op == ImGuizmo::SCALE))
				op = ImGuizmo::SCALE;
			break;
		case Section::Handles:
		{
			if (Tool("##Pivot", settings.center ? "Scene.focus-centered" : "Scene.transform-point", "Handle position (Z)", false, label, true))
				ImGui::OpenPopup("Pivot");
			if (Dropdown("Pivot"))
			{
				if (ImGui::MenuItem("Center", nullptr, settings.center))
					settings.center = true;
				if (ImGui::MenuItem("Pivot", nullptr, !settings.center))
					settings.center = false;
				ImGui::EndPopup();
			}
			ImGui::SameLine(0, 1);
			const int space = int(settings.space);
			if (Tool("##Space", spaceIcons[space], "Handle orientation (X) - Scale uses local axes", false,
					expanded ? group.labels[1] : nullptr, true))
				ImGui::OpenPopup("Space");
			if (Dropdown("Space"))
			{
				for (int i = 0; i < 3; ++i)
				{
					if (ImGui::MenuItem(spaces[i], nullptr, i == space))
						settings.space = SceneSpace(i);
				}
				ImGui::EndPopup();
			}
			break;
		}
		case Section::Grid:
			if (Tool("##Grid", "Scene.grid-4x4", "Show grid", settings.gridVisible, label))
				settings.gridVisible = !settings.gridVisible;
			Arrow("Grid settings");
			if (Dropdown("Grid settings"))
			{
				Grid(settings, scene);
				ImGui::EndPopup();
			}
			break;
		case Section::Snap:
		{
			Gizmos::SnapSettings& snap = settings.snaps;
			if (Tool("##SnapMove", "Scene.ruler-measure", "Snap movement (hold Ctrl to invert)", snap.move, label))
				snap.move = !snap.move;
			ImGui::SameLine(0, 1);
			if (Tool("##SnapRotate", "Scene.angle", "Snap rotation (hold Ctrl to invert)", snap.rotate, expanded ? group.labels[1] : nullptr))
				snap.rotate = !snap.rotate;
			ImGui::SameLine(0, 1);
			if (Tool("##SnapScale", "Scene.arrows-diagonal-2", "Snap scale (hold Ctrl to invert)", snap.scale,
					expanded ? group.labels[2] : nullptr))
				snap.scale = !snap.scale;
			Arrow("Snap settings");
			if (Dropdown("Snap settings"))
			{
				Snaps(snap);
				ImGui::EndPopup();
			}
			break;
		}
		case Section::Gizmos:
			if (Tool("##Gizmos", "Scene.3d-cube-sphere", "Show gizmos", settings.gizmos, label))
				settings.gizmos = !settings.gizmos;
			Arrow("Gizmo settings");
			if (Dropdown("Gizmo settings"))
			{
				Layers(settings);
				ImGui::EndPopup();
			}
			break;
		case Section::Mode:
			if (Tool("##DrawMode", ModeIcon(settings.mode), expanded ? "Draw mode and environment" : SceneSettings::ModeName(settings.mode),
					false, label, true))
			{
				ImGui::OpenPopup("Draw mode");
			}
			if (Dropdown("Draw mode"))
			{
				for (DrawMode mode : {DrawMode::Wireframe, DrawMode::ShadedWireframe, DrawMode::Unlit, DrawMode::Shaded})
				{
					ImGui::ImageWithBg(ImGui::GetLabelIcon(ModeIcon(mode)), {ImGui::GetFontSize(), ImGui::GetFontSize()}, {0, 0}, {1, 1}, {},
						ImGui::GetStyleColorVec4(ImGuiCol_Text));
					ImGui::SameLine();
					if (ImGui::MenuItem(SceneSettings::ModeName(mode), nullptr, settings.mode == mode))
						settings.mode = mode;
				}
				ImGui::SeparatorText("Environment");
				ImGui::Checkbox("Scene lighting", &renderer.sceneLighting);
				ImGui::Checkbox("Skybox", &renderer.sceneSky);
				ImGui::Checkbox("Fog", &renderer.sceneFog);
				ImGui::EndPopup();
			}
			break;
		case Section::Effects:
			if (Tool("##Effects", "Scene.sparkles", "Post-processing in the Scene view", settings.effects, label, true))
				ImGui::OpenPopup("Post-processing");
			if (Dropdown("Post-processing"))
			{
				if (scene.root)
					Effects(settings, *scene.root);
				ImGui::EndPopup();
			}
			break;
	}
	ImGui::PopID();
}

int SceneToolbar::FitGroups(Group* groups, int count, float available, float& centerGap)
{
	// Keep the view controls icon-only. Expand the editing controls when space allows.
	float used = (count - 1) * gap;
	for (int i = 0; i < count; ++i)
		used += groups[i].Measure(false);
	int visible = count;
	if (used > available)
	{
		used += Width() + 2 * inset + gap;
		while (visible && used > available)
		{
			--visible;
			used -= groups[visible].Measure(false) + gap;
		}
	}
	for (SceneToolbar::Section section : {Section::Rect, Section::Snap, Section::Handles})
	{
		for (int i = 0; i < visible; ++i)
		{
			SceneToolbar::Group& group = groups[i];
			if (group.section != section)
				continue;
			const float extra = group.Measure(true) - group.Measure(false);
			if (used + extra <= available)
			{
				group.expanded = true;
				used += extra;
			}
			break;
		}
	}
	centerGap = ImMax(0.f, available - used);
	return visible;
}

float SceneToolbar::Height()
{
	return margin + ImGui::GetFrameHeight() + 2 * inset;
}

void SceneToolbar::DrawPill(const ImRect& area)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float rounding = area.GetHeight() * .5f;
	list->AddRectFilled(area.Min, area.Max, ImGui::GetColorU32(ImGuiCol_WindowBg, .95f), rounding);
	list->AddRect(area.Min, area.Max, ImGui::GetColorU32(ImGuiCol_Text, .18f), rounding);
}

bool SceneToolbar::Draw(
	SceneSettings& settings, SceneProperties& scene, Renderer& renderer, UIEditor::SceneTool& canvas, SceneFind& find, bool input)
{
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float available = ImGui::GetContentRegionAvail().x - 2 * margin;
	const float height = Height() - margin;
	const bool stopped = GameTime::IsStopped();
	const bool rect = stopped && canvas.Active();

	// Keep the command available even when Snap is in the overflow or the Canvas is open.
	if (openSnaps)
	{
		openSnaps = false;
		ImGui::OpenPopup("Snap Settings##Palette");
		ImGui::SetNextWindowPos({origin.x + margin, origin.y + Height() + gap}, ImGuiCond_Appearing);
	}
	if (ImGui::BeginPopup("Snap Settings##Palette"))
	{
		ImGui::SeparatorText("Snap Settings");
		Snaps(settings.snaps);
		ImGui::EndPopup();
	}

	std::array<Group, 9> groups{};
	int count = 0;
	if (stopped)
		groups[count++] = {Section::Canvas, "SceneCanvas", 1, {rect ? "3D" : "2D / Rect"}};
	if (!rect)
	{
		groups[count++] = {Section::Mode, "SceneDrawMode", 1, {SceneSettings::ModeName(settings.mode)}};
		groups[count++] = {Section::Effects, "SceneEffects", 1, {"Effects"}};
		groups[count++] = {Section::Grid, "SceneGrid", 1, {"Grid"}};
		groups[count++] = {Section::Gizmos, "SceneGizmos", 1, {"Gizmos"}};
	}
	if (stopped)
		groups[count++] = {Section::Audio, "SceneAudio", 1, {"Audio"}};
	const int right = count;
	char move[24], rotate[24], scale[24];
	if (rect)
	{
		groups[count++] = {Section::Rect, "SceneRect", 2, {"Snap", "Isolate"}};
	}
	else
	{
		const Gizmos::SnapSettings snap = settings.Snapping();
		ImFormatString(move, sizeof(move), "%.4g", snap.absolute ? snap.cell : snap.distance);
		ImFormatString(rotate, sizeof(rotate), "%.4g\xC2\xB0", snap.angle);
		ImFormatString(scale, sizeof(scale), "%.4g", snap.amount);
		groups[count++] = {Section::Transform, "SceneTransforms", 3};
		groups[count++] = {Section::Handles, "SceneHandles", 2, {settings.center ? "Center" : "Pivot", spaces[int(settings.space)]}};
		groups[count++] = {Section::Snap, "SceneSnapping", 3, {move, rotate, scale}};
	}

	// Reserve the current node before expanding labels. Keep More accessible on narrow viewports.
	const float reserved = ImClamp(available - Width() - 2 * inset - gap, 0.f, 11 * ImGui::GetFontSize() + gap);
	float centerGap = 0;
	const int visible = FitGroups(groups.data(), count, available - reserved, centerGap);
	centerGap += reserved;

	bool hovered = false;
	float x = origin.x + margin;
	const float y = origin.y + margin;
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings;
	if (!input)
		flags |= ImGuiWindowFlags_NoInputs;
	for (int i = 0; i < count; ++i)
	{
		const bool more = i == visible;
		const Group& group = groups[i];
		const float width = more ? Width() + 2 * inset : group.Measure(group.expanded);
		if (i == right || (more && i < right))
		{
			const float center = origin.x + margin + available * .5f;
			const float end = x + centerGap - gap;
			const float half = ImMin(center - x, end - center);
			ImRect bounds({x, y}, {end, y + height});
			if (half * 2 >= reserved)
			{
				bounds.Min.x = center - half;
				bounds.Max.x = center + half;
			}
			if (bounds.GetWidth() > 0 && find.Breadcrumb(bounds, input))
				hovered = true;
			x += centerGap;
		}
		const ImVec2 pos(x, y);
		const ImVec2 end(x + width, y + height);
		if (ImGui::IsMouseHoveringRect(pos, end))
			hovered = true;
		ImGui::SetCursorScreenPos(pos);
		if (ImGui::BeginChild(more ? "SceneMore" : group.name, {width, height}, 0, flags | ImGuiWindowFlags_NoBackground))
		{
			DrawPill({pos, end});
			ImGui::SetCursorPos({inset, inset});
			if (more)
			{
				if (Tool("##More", "Icon.More", "More Scene tools"))
					ImGui::OpenPopup("More Scene tools");
				if (Dropdown("More Scene tools"))
				{
					for (int j = visible; j < count; ++j)
						DrawGroup(groups[j], true, settings, scene, renderer, canvas);
					ImGui::EndPopup();
				}
			}
			else
				DrawGroup(group, group.expanded, settings, scene, renderer, canvas);
		}
		ImGui::EndChild();
		if (more)
			break;
		x += width + gap;
	}
	return hovered;
}
