#include "ProjectCatalog.h"
#include "Tools/NlohmannUtilities.h"
#include "SceneSettings.h"
#include "Tools/MathGeoLibUtilities.h"
#include "ModuleCamera3D.h"
#include "Globals.h"
#include <algorithm>
#include "Authoring.h"
#include "GameObject.h"
#include "ComponentLight.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "imgui.h"
#include "ImGuizmo/ImGuizmo.h"
#include "SDL3/SDL.h"

using Json = nlohmann::ordered_json;

bool SceneLayer::Visible(bool selected) const
{
	return visibility == SceneVisibility::Always || (selected && visibility == SceneVisibility::Selected);
}

Quat SceneGrid::Rotation() const
{
	return MathGeoLibUtilities::FromEulerDegrees(angles);
}

ScenePlane SceneGrid::Plane(const Camera& camera) const
{
	if (camera.frustum.type != OrthographicFrustum || !angles.Equals(float3::zero))
		return plane;
	const float3& front = camera.frustum.front;
	if (fabsf(front.x) > .99999f)
		return ScenePlane::YZ;
	if (fabsf(front.y) > .99999f)
		return ScenePlane::XZ;
	if (fabsf(front.z) > .99999f)
		return ScenePlane::XY;
	return plane;
}

namespace
{
	const std::map<std::string, SceneLayer> defaultLayers = {{"Camera", {"Camera", "Hierarchy.camera", true, SceneVisibility::Always}},
		{"Directional", {"Directional Light", "Hierarchy.sun", true}}, {"Point", {"Point Light", "Hierarchy.bulb", true}},
		{"Spot", {"Spot Light", "Hierarchy.bulb", true}}, {"Area", {"Area Light", "Hierarchy.bulb", true}},
		{"MeshRenderer", {"Mesh Renderer", "Hierarchy.cube", true, SceneVisibility::Off}}, {"Rigidbody", {"Rigidbody", "Scene.weight"}},
		{"CharacterController", {"Character Controller", "Scene.capsule"}}, {"BoxCollider", {"Box Collider", "Hierarchy.box"}},
		{"SphereCollider", {"Sphere Collider", "Scene.sphere"}}, {"CapsuleCollider", {"Capsule Collider", "Scene.capsule"}},
		{"MeshCollider", {"Mesh Collider", "Scene.vector-triangle"}}, {"FixedJoint", {"Fixed Joint", "Scene.link"}},
		{"HingeJoint", {"Hinge Joint", "Scene.link"}}, {"SliderJoint", {"Slider Joint", "Scene.link"}},
		{"DistanceJoint", {"Distance Joint", "Scene.link"}}, {"BallJoint", {"Ball Joint", "Scene.link"}}};
}

SceneSettings::SceneSettings() : operation(ImGuizmo::TRANSLATE), layers(defaultLayers)
{
}

const char* SceneSettings::LightName(GameObject* object)
{
	return LightSettings::TypeName(object->GetComponent<ComponentLight>(LIGHT)->settings.type);
}

const char* SceneSettings::ObjectIcon(GameObject* object)
{
	if (!object->parent)
		return "Hierarchy.hierarchy";
	if (!object->prefab.is_null())
		return "Hierarchy.packages";
	if (!object->GetComponent(TRANSFORM))
		return "Hierarchy.square-dashed";
	if (object->GetComponent(CAMERA))
		return defaultLayers.at("Camera").icon;
	if (object->GetComponent(LIGHT))
		return defaultLayers.at(LightName(object)).icon;
	if (object->GetComponent(MESH_RENDERER))
		return defaultLayers.at("MeshRenderer").icon;
	if (object->GetComponent(SCRIPT))
		return "Hierarchy.file-code";
	if (object->GetComponent(RIGIDBODY))
		return defaultLayers.at("Rigidbody").icon;
	if (object->GetComponent(CHARACTER_CONTROLLER))
		return defaultLayers.at("CharacterController").icon;
	if (ComponentColliders* colliders = object->GetComponent<ComponentColliders>(COLLIDERS))
	{
		if (!colliders->entries.empty())
			return defaultLayers.at(colliders->entries.front().shape).icon;
	}
	if (ComponentJoints* joints = object->GetComponent<ComponentJoints>(JOINTS))
	{
		if (!joints->entries.empty())
			return defaultLayers.at(joints->entries.front().shape).icon;
	}
	return "Hierarchy.point";
}

float SceneSettings::GizmoOpacity(bool selected, float pixels) const
{
	const float opacity = selected ? 1.f : .35f;
	if (!fade)
		return opacity;
	return opacity * std::clamp(pixels / fadeSize, 0.f, 1.f);
}

SceneHighlight SceneSettings::Highlight(GameObject* object) const
{
	if (object->selected)
		return SceneHighlight::Selected;
	SceneHighlight highlight = SceneHighlight::None;
	for (GameObject* node = object; node; node = node->parent)
	{
		if (!findHover.empty() && node->uuid == findHover && (node == object || !node->GetComponent(TRANSFORM)))
		{
			return SceneHighlight::Preview;
		}
		if (node->selected)
			highlight = SceneHighlight::Child;
	}
	return highlight;
}

unsigned SceneSettings::HighlightColor(SceneHighlight highlight)
{
	switch (highlight)
	{
		case SceneHighlight::Selected:
			return IM_COL32(255, 155, 44, 240);
		case SceneHighlight::Child:
			return IM_COL32(72, 157, 255, 228);
		case SceneHighlight::Preview:
			return IM_COL32(240, 244, 250, 230);
		default:
			return 0;
	}
}

const char* SceneSettings::ModeName(DrawMode mode)
{
	switch (mode)
	{
		case DrawMode::Wireframe:
			return "Wireframe";
		case DrawMode::ShadedWireframe:
			return "Shaded Wireframe";
		case DrawMode::Unlit:
			return "Unlit";
		default:
			return "Shaded";
	}
}

DrawMode SceneSettings::ParseMode(const std::string& value)
{
	for (DrawMode mode : {DrawMode::Shaded, DrawMode::Wireframe, DrawMode::ShadedWireframe, DrawMode::Unlit})
	{
		if (value == ModeName(mode))
			return mode;
	}
	throw std::invalid_argument("Unknown Scene draw mode");
}

void SceneSettings::RefreshScripts()
{
	const Authoring::Project& project = Authoring::GetProject();
	const std::string assembly = project.Assembly();
	if (assembly == scriptAssembly)
		return;
	scriptAssembly = assembly;
	for (std::pair<const std::string, SceneSettings::ScriptLayer>& nameEntry : scripts)
	{
		SceneSettings::ScriptLayer& layer = nameEntry.second;
		layer.draws = false;
		layer.icon.clear();
	}
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : project.Types().items())
	{
		const std::string& name = nameEntry.key();
		const nlohmann::ordered_json& type = nameEntry.value();
		ScriptLayer& layer = scripts[name];
		layer.draws = type.value("gizmos", false);
		layer.icon = type.value("sceneIcon", "");
	}
}

Gizmos::SnapSettings SceneSettings::Snapping() const
{
	Gizmos::SnapSettings result = snaps;
	result.absolute = snaps.absolute && space != SceneSpace::Local;
	result.origin = grid.position;
	result.grid = grid.Rotation();
	result.cell = grid.size;
	return result;
}

void SceneSettings::Load()
{
	try
	{
		std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("Lightsteam", "Engine"), SDL_free);
		if (!path)
			return;
		const size_t key = std::hash<std::string>{}(Projects::Utf8(std::filesystem::current_path()));
		file = Projects::FromUtf8(path.get()) / "Scene" / (std::to_string(key) + ".json");
		if (!std::filesystem::exists(file))
			return;
		saved = GameFiles::Read(file);
		Json data = Json::parse(saved);
		const int tool = data.value("tool", operation);
		if (tool == ImGuizmo::TRANSLATE || tool == ImGuizmo::ROTATE || tool == ImGuizmo::SCALE)
			operation = tool;
		center = data.value("center", center);
		space = SceneSpace(std::clamp(data.value("space", int(space)), 0, 2));
		mode = ParseMode(data.value("mode", ModeName(mode)));
		effects = data.value("effects", effects);
		hiddenEffects = data.value("hiddenEffects", hiddenEffects);
		gridVisible = data.value("grid", gridVisible);
		grid.drawOnTop = data.value("gridOnTop", grid.drawOnTop);
		locked = data.value("locked", locked);
		flySpeed = ModuleCamera3D::ClampFlySpeed(data.value("flySpeed", flySpeed));
		grid.plane = ScenePlane(std::clamp(data.value("plane", int(grid.plane)), 0, 2));
		grid.size = std::clamp(data.value("size", grid.size), .001f, 100000.f);
		grid.opacity = std::clamp(data.value("opacity", grid.opacity), 0.f, 1.f);
		for (int i = 0; i < 3; ++i)
		{
			grid.position[i] = data.at("position").at(i).get<float>();
			grid.angles[i] = data.at("angles").at(i).get<float>();
		}
		snaps.move = data.value("move", snaps.move);
		snaps.rotate = data.value("rotate", snaps.rotate);
		snaps.scale = data.value("scale", snaps.scale);
		snaps.absolute = data.value("absolute", snaps.absolute);
		snaps.distance = std::clamp(data.value("distance", snaps.distance), .001f, 100000.f);
		snaps.angle = std::clamp(data.value("angle", snaps.angle), .001f, 360.f);
		snaps.amount = std::clamp(data.value("amount", snaps.amount), .001f, 10000.f);
		gizmos = data.value("gizmos", gizmos);
		spatialIcons = data.value("spatialIcons", spatialIcons);
		icons3D = data.value("3D", icons3D);
		fade = data.value("fade", fade);
		outline = data.value("outline", outline);
		selectionWire = data.value("wire", selectionWire);
		debugLines = data.value("debug", debugLines);
		vertexNormals = data.value("vertex", vertexNormals);
		faceNormals = data.value("face", faceNormals);
		iconSize = std::clamp(data.value("icons", iconSize), .1f, 4.f);
		fadeSize = std::clamp(data.value("threshold", fadeSize), 1.f, 64.f);
		for (const NlohmannUtilities::Item<nlohmann::ordered_json>& nameEntry : data["layers"].items())
		{
			const std::string& name = nameEntry.key();
			nlohmann::ordered_json& entry = nameEntry.value();
			if (!layers.contains(name))
				continue;
			SceneLayer& layer = layers.at(name);
			// Old preferences wrote every icon flag, including the default off for physics and meshes.
			const bool oldOptIn = !data.contains("spatialIcons") && name != "Camera" && name != "Directional" && name != "Point" &&
				name != "Spot" && name != "Area";
			layer.showIcon = oldOptIn || entry.value("icon", layer.showIcon);
			layer.visibility = SceneVisibility(std::clamp(entry.value("state", int(layer.visibility)), 0, 2));
		}
		for (const NlohmannUtilities::Item<nlohmann::ordered_json>& nameEntry : data["scripts"].items())
		{
			const std::string& name = nameEntry.key();
			nlohmann::ordered_json& entry = nameEntry.value();
			scripts[name].showIcon = entry.value("icon", true);
			scripts[name].visible = entry.value("visible", true);
		}
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot load Scene preferences: %s", e.what());
	}
}

void SceneSettings::Save()
{
	if (file.empty())
		return;
	try
	{
		auto vector = [](float3 v)
		{
			return Json::array({v.x, v.y, v.z});
		};
		Json data = {{"tool", operation}, {"center", center}, {"space", int(space)}, {"mode", ModeName(mode)}, {"effects", effects},
			{"hiddenEffects", hiddenEffects}, {"grid", gridVisible}, {"gridOnTop", grid.drawOnTop}, {"plane", int(grid.plane)},
			{"size", grid.size}, {"opacity", grid.opacity}, {"position", vector(grid.position)}, {"angles", vector(grid.angles)},
			{"locked", locked}, {"flySpeed", flySpeed}, {"move", snaps.move}, {"rotate", snaps.rotate}, {"scale", snaps.scale},
			{"absolute", snaps.absolute}, {"distance", snaps.distance}, {"angle", snaps.angle}, {"amount", snaps.amount}, {"gizmos", gizmos},
			{"3D", icons3D}, {"fade", fade}, {"outline", outline}, {"wire", selectionWire}, {"debug", debugLines}, {"vertex", vertexNormals},
			{"face", faceNormals}, {"icons", iconSize}, {"threshold", fadeSize}, {"spatialIcons", spatialIcons}};
		for (const std::pair<const std::string, SceneLayer>& nameEntry : layers)
		{
			const std::string& name = nameEntry.first;
			const SceneLayer& layer = nameEntry.second;
			data["layers"][name] = {{"icon", layer.showIcon}, {"state", int(layer.visibility)}};
		}
		for (const std::pair<const std::string, SceneSettings::ScriptLayer>& nameEntry : scripts)
		{
			const std::string& name = nameEntry.first;
			const SceneSettings::ScriptLayer& layer = nameEntry.second;
			if (layer.showIcon && layer.visible)
				continue;
			data["scripts"][name] = {{"icon", layer.showIcon}, {"visible", layer.visible}};
		}
		const std::string text = data.dump(2);
		if (saved == text)
			return;
		std::filesystem::create_directories(file.parent_path());
		GameFiles::Replace(file, text);
		saved = text;
	}
	catch (const std::exception& e)
	{
		LOG(LOG_TYPE::ATTENTION, "Cannot save Scene preferences: %s", e.what());
	}
}
