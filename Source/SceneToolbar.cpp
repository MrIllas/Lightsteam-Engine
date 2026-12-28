#include "SceneToolbar.h"
#include "Renderer.h"
#include "ModuleScene.h"
#include "GameObject.h"
#include "ComponentTransform.h"
#include "ImGuizmo/ImGuizmo.h"
#include <algorithm>

namespace
{
	const char* spaces[] = {"Local", "Global", "Grid"};
	const char* spaceIcons[] = {"Hierarchy.cube", "Scene.world", "Scene.grid-4x4"};
	const char* planeNames[] = {"XZ", "XY", "YZ"};
	const char* states[] = {"Off", "Selected", "Always"};

	const char* ModeIcon(DrawMode mode)
	{
		switch (mode)
		{
		case DrawMode::Wireframe: return "Scene.view-360";
		case DrawMode::ShadedWireframe: return "Scene.sphere";
		case DrawMode::Unlit: return "Scene.circle-filled";
		default: return "Scene.circle-half";
		}
	}

	float Width(const char* label = nullptr, bool arrow = false)
	{
		float width = ImGui::GetFrameHeight() + 4;
		if (label) width += ImGui::CalcTextSize(label).x + 5;
		if (arrow) width += ImGui::GetFontSize();
		return width;
	}

	bool Tool(const char* id, const char* icon, const char* tip, bool active = false, const char* label = nullptr, bool arrow = false)
	{
		const auto height = ImGui::GetFrameHeight();
		const auto size = ImGui::GetFontSize();
		auto pos = ImGui::GetCursorScreenPos();
		const float width = Width(label, arrow);
		auto* list = ImGui::GetWindowDrawList();
		ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(active ? ImGuiCol_ButtonActive : ImGuiCol_Button));
		const bool pressed = ImGui::Button(id, {width, height});
		ImGui::PopStyleColor();
		ImGui::SetItemTooltip("%s", tip);
		const auto tint = ImGui::GetColorU32(ImGuiCol_Text);
		float y = pos.y + (height - size) * .5f;
		float x = pos.x + (Width() - size) * .5f;
		if (auto image = ImGui::GetLabelIcon(icon))
		{
			list->AddImage(image, {x, y}, {x + size, y + size}, {0, 0}, {1, 1}, tint);
		}
		if (label) list->AddText({pos.x + Width(), y}, tint, label);
		if (arrow)
		{
			x = pos.x + width - size * .6f;
			y = pos.y + height * .5f;
			float r = size * .22f;
			list->AddTriangleFilled({x - r, y - r / 2}, {x + r, y - r / 2}, {x, y + r / 2}, tint);
		}
		return pressed;
	}

	bool Dropdown(const char* popup)
	{
		auto bottom = ImGui::GetItemRectMax();
		const auto* viewport = ImGui::GetWindowViewport();
		bool right = bottom.x > viewport->GetCenter().x;
		if (!right) bottom.x = ImGui::GetItemRectMin().x;
		ImGui::SetNextWindowPos(bottom, ImGuiCond_Appearing, {right ? 1.f : 0.f, 0.f});
		return ImGui::BeginPopup(popup);
	}

	void Arrow(const char* popup)
	{
		ImGui::SameLine(0, 1);
		if (ImGui::ArrowButton("##options", ImGuiDir_Down)) ImGui::OpenPopup(popup);
		ImGui::SetItemTooltip("%s", popup);
	}

	void Value(const char* name, float& value, float maximum)
	{
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
		ImGui::DragFloat(name, &value, .01f, .001f, maximum, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		if (!std::isfinite(value) || value <= 0) value = .001f;
	}

	void IconToggle(const char* icon, bool& value)
	{
		float size = ImGui::GetFontSize();
		auto tint = ImGui::GetStyleColorVec4(value ? ImGuiCol_Text : ImGuiCol_TextDisabled);
		if (ImGui::ImageButton("##icon", ImGui::GetLabelIcon(icon), {size, size}, {0, 0}, {1, 1}, {}, tint)) value = !value;
		ImGui::SetItemTooltip(value ? "Hide icon" : "Show icon");
	}
}

void SceneToolbar::Grid(SceneSettings& settings, SceneProperties& scene)
{
	auto& grid = settings.grid;
	int plane = int(grid.plane);
	ImGui::SetNextItemWidth(100);
	if (ImGui::Combo("Plane", &plane, planeNames, 3)) grid.plane = ScenePlane(plane);
	Value("Cell size", grid.size, 100000.f);
	ImGui::SliderFloat("Opacity", &grid.opacity, 0.f, 1.f);
	ImGui::Checkbox("Draw on top of meshes", &grid.drawOnTop);
	ImGui::DragFloat3("Position", grid.position.ptr(), .05f);
	ImGui::DragFloat3("Rotation", grid.angles.ptr(), .5f, 0, 0, "%.1f");
	auto* selected = scene.GetSelectedGO();
	auto* transform = selected ? selected->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
	ImGui::BeginDisabled(!transform);
	if (ImGui::Button("Align to selected") && transform)
	{
		grid.position = transform->GetWorldMatrix().Transposed().TranslatePart();
		grid.angles = transform->GetWorldRotation().ToEulerXYZ() * math::RadToDeg(1.f);
	}
	ImGui::EndDisabled();
	if (ImGui::Button("Reset to world"))
	{
		grid.position = grid.angles = float3::zero;
		grid.plane = ScenePlane::XZ;
	}
	ImGui::SameLine();
	if (ImGui::Button("Reset all")) grid = {};
}

void SceneToolbar::Snaps(Gizmos::SnapSettings& snaps)
{
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
	int mode = snaps.absolute ? 1 : 0;
	if (ImGui::Combo("Movement", &mode, "Incremental\0Absolute\0")) snaps.absolute = mode == 1;
	Value("Move (units)", snaps.distance, 100000.f);
	Value("Rotate (degrees)", snaps.angle, 360.f);
	Value("Scale", snaps.amount, 10000.f);
	if (snaps.absolute)
	{
		ImGui::TextDisabled("Absolute uses grid cells.");
		ImGui::TextDisabled("Local uses the move step.");
	}
	if (ImGui::Button("Reset defaults")) snaps = {};
}

void SceneToolbar::Layers(SceneSettings& settings)
{
	float unit = ImGui::GetFontSize();
	ImGui::SeparatorText("General");
	ImGui::Checkbox("3D Icons", &settings.icons3D);
	ImGui::SameLine(unit * 10);
	ImGui::SetNextItemWidth(unit * 10);
	ImGui::SliderFloat("##Icon size", &settings.iconSize, .1f, 4.f, "%.2fx");
	ImGui::SetItemTooltip("Icon size");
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
		{unit * 22, (std::min)(unit * 17, ImGui::GetIO().DisplaySize.y * .38f)})) return;
	ImGui::TableSetupColumn("Component", ImGuiTableColumnFlags_WidthStretch);
	ImGui::TableSetupColumn("Icon", ImGuiTableColumnFlags_WidthFixed, unit * 2.4f);
	ImGui::TableSetupColumn("Gizmo", ImGuiTableColumnFlags_WidthFixed, unit * 6.7f);
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableHeadersRow();
	for (auto& [name, layer] : settings.layers)
	{
		if (!filter.PassFilter(layer.label)) continue;
		ImGui::PushID(name.c_str());
		ImGui::TableNextColumn();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(layer.label);
		ImGui::TableNextColumn();
		IconToggle(layer.icon, layer.showIcon);
		ImGui::TableNextColumn();
		int index = int(layer.visibility);
		ImGui::SetNextItemWidth(-1);
		if (ImGui::Combo("##State", &index, states, 3)) layer.visibility = SceneVisibility(index);
		ImGui::PopID();
	}
	bool firstScript = true;
	for (auto& [name, script] : settings.scripts)
	{
		if ((!script.draws && script.icon.empty()) || !filter.PassFilter(name.c_str())) continue;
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
		if (!script.icon.empty()) IconToggle("Hierarchy.file-code", script.showIcon);
		ImGui::TableNextColumn();
		if (script.draws) ImGui::Checkbox("##Visible", &script.visible);
		ImGui::PopID();
	}
	ImGui::EndTable();
}

void SceneToolbar::Group(int index, bool labels, SceneSettings& settings, SceneProperties& scene, Renderer& renderer)
{
	ImGui::PushID(index);
	auto& op = settings.operation;
	switch (index)
	{
	case 0:
		if (Tool("##Move", "Scene.arrows-move", "Move (W)", op == ImGuizmo::TRANSLATE)) op = ImGuizmo::TRANSLATE;
		ImGui::SameLine(0, 1);
		if (Tool("##Rotate", "Scene.rotate", "Rotate (E)", op == ImGuizmo::ROTATE)) op = ImGuizmo::ROTATE;
		ImGui::SameLine(0, 1);
		if (Tool("##Scale", "Scene.resize", "Scale (R)", op == ImGuizmo::SCALE)) op = ImGuizmo::SCALE;
		break;
	case 1:
	{
		const char* pivot = settings.center ? "Center" : "Pivot";
		if (Tool("##Pivot", settings.center ? "Scene.focus-centered" : "Scene.transform-point", "Handle position (Z)", false,
			labels ? pivot : nullptr, true)) ImGui::OpenPopup("Pivot");
		if (Dropdown("Pivot"))
		{
			if (ImGui::MenuItem("Center", nullptr, settings.center)) settings.center = true;
			if (ImGui::MenuItem("Pivot", nullptr, !settings.center)) settings.center = false;
			ImGui::EndPopup();
		}
		ImGui::SameLine(0, 1);
		const int space = int(settings.space);
		if (Tool("##Space", spaceIcons[space], "Handle orientation (X) - Scale uses local axes", false,
			labels ? spaces[space] : nullptr, true)) ImGui::OpenPopup("Space");
		if (Dropdown("Space"))
		{
			for (int i = 0; i < 3; ++i)
			{
				if (ImGui::MenuItem(spaces[i], nullptr, i == space)) settings.space = SceneSpace(i);
			}
			ImGui::EndPopup();
		}
		break;
	}
	case 2:
		if (Tool("##Grid", "Scene.grid-4x4", "Show grid", settings.gridVisible)) settings.gridVisible = !settings.gridVisible;
		Arrow("Grid settings");
		if (Dropdown("Grid settings"))
		{
			Grid(settings, scene);
			ImGui::EndPopup();
		}
		break;
	case 3:
	{
		auto& snap = settings.snaps;
		if (Tool("##SnapMove", "Scene.ruler-measure", "Snap movement (hold Ctrl to invert)", snap.move)) snap.move = !snap.move;
		ImGui::SameLine(0, 1);
		if (Tool("##SnapRotate", "Scene.angle", "Snap rotation (hold Ctrl to invert)", snap.rotate)) snap.rotate = !snap.rotate;
		ImGui::SameLine(0, 1);
		if (Tool("##SnapScale", "Scene.arrows-diagonal-2", "Snap scale (hold Ctrl to invert)", snap.scale)) snap.scale = !snap.scale;
		Arrow("Snap settings");
		if (Dropdown("Snap settings"))
		{
			Snaps(snap);
			ImGui::EndPopup();
		}
		break;
	}
	case 4:
		if (Tool("##Gizmos", "Scene.3d-cube-sphere", "Show gizmos", settings.gizmos)) settings.gizmos = !settings.gizmos;
		Arrow("Gizmo settings");
		if (Dropdown("Gizmo settings"))
		{
			Layers(settings);
			ImGui::EndPopup();
		}
		break;
	case 5:
		if (Tool("##DrawMode", ModeIcon(settings.mode), SceneSettings::ModeName(settings.mode), false, nullptr, true))
		{
			ImGui::OpenPopup("Draw mode");
		}
		if (Dropdown("Draw mode"))
		{
			for (auto mode : {DrawMode::Wireframe, DrawMode::ShadedWireframe, DrawMode::Unlit, DrawMode::Shaded})
			{
				ImGui::ImageWithBg(ImGui::GetLabelIcon(ModeIcon(mode)), {ImGui::GetFontSize(), ImGui::GetFontSize()},
					{0, 0}, {1, 1}, {}, ImGui::GetStyleColorVec4(ImGuiCol_Text));
				ImGui::SameLine();
				if (ImGui::MenuItem(SceneSettings::ModeName(mode), nullptr, settings.mode == mode)) settings.mode = mode;
			}
			ImGui::SeparatorText("Effects");
			ImGui::Checkbox("Scene lighting", &renderer.sceneLighting);
			ImGui::Checkbox("Skybox", &renderer.sceneSky);
			ImGui::Checkbox("Fog", &renderer.sceneFog);
			ImGui::Checkbox("Post-processing", &renderer.scenePost);
			ImGui::EndPopup();
		}
		break;
	}
	ImGui::PopID();
}

void SceneToolbar::Draw(SceneSettings& settings, SceneProperties& scene, Renderer& renderer)
{
	// Palette access must also work when the snap controls are in the overflow menu.
	if (openSnaps)
	{
		openSnaps = false;
		ImGui::OpenPopup("Snap Settings##Palette");
		ImGui::SetNextWindowPos(ImGui::GetCursorScreenPos(), ImGuiCond_Appearing);
	}
	if (ImGui::BeginPopup("Snap Settings##Palette"))
	{
		ImGui::SeparatorText("Snap Settings");
		Snaps(settings.snaps);
		ImGui::EndPopup();
	}
	const float height = ImGui::GetFrameHeight();
	const float width = ImGui::GetContentRegionAvail().x;
	const float button = Width();
	const float gap = 9;
	float sizes[] = {button * 3 + 2, Width("Center", true) + Width("Global", true) + 1,
		button + height + 1, button * 3 + height + 3, button + height + 1, Width(nullptr, true)};
	float full = 5 * gap;
	for (float size : sizes) full += size;
	const bool labels = width >= full;
	if (!labels) sizes[1] = Width(nullptr, true) * 2 + 1;
	float used = 0;
	for (int i = 0; i < 6; ++i)
	{
		if (i)
		{
			ImGui::SameLine(0, gap);
			if (i == 5)
			{
				const float extra = ImGui::GetContentRegionAvail().x - sizes[i] - ImGui::GetStyle().WindowPadding.x;
				if (extra > 0) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + extra);
			}
			auto pos = ImGui::GetCursorScreenPos();
			ImGui::GetWindowDrawList()->AddLine({pos.x - 5, pos.y + 3}, {pos.x - 5, pos.y + height - 3}, ImGui::GetColorU32(ImGuiCol_Separator));
			used += gap;
		}
		if (used + sizes[i] + (i < 5 ? button + gap : 0) > width && !labels)
		{
			if (Tool("##More", "Icon.More", "More Scene tools")) ImGui::OpenPopup("More Scene tools");
			if (Dropdown("More Scene tools"))
			{
				for (; i < 6; ++i) Group(i, true, settings, scene, renderer);
				ImGui::EndPopup();
			}
			break;
		}
		Group(i, labels, settings, scene, renderer);
		used += sizes[i];
	}
}
