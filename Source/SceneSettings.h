#pragma once

#include "Camera.h"
#include "Gizmos/Gizmos.h"
#include <filesystem>
#include <map>
#include <set>

class GameObject;

enum class SceneSpace
{
	Local,
	Global,
	Grid
};
enum class ScenePlane
{
	XZ,
	XY,
	YZ
};
enum class SceneVisibility
{
	Off,
	Selected,
	Always
};
enum class SceneHighlight
{
	None,
	Child,
	Selected,
	Preview
};

struct SceneLayer
{
	const char* label;
	const char* icon;
	bool showIcon = true;
	SceneVisibility visibility = SceneVisibility::Selected;
	bool Visible(bool selected) const;
};

struct SceneGrid
{
	float3 position = float3::zero;
	float3 angles = float3::zero;
	float size = 1.f;
	float opacity = .55f;
	bool drawOnTop = false;
	ScenePlane plane = ScenePlane::XZ;

	Quat Rotation() const;
	ScenePlane Plane(const Camera& camera) const;
};

class SceneSettings
{
public:
	SceneSettings();
	void Load();
	void Save();
	void RefreshScripts();
	Gizmos::SnapSettings Snapping() const;
	float GizmoOpacity(bool selected, float pixels) const;
	SceneHighlight Highlight(GameObject* object) const;
	static unsigned HighlightColor(SceneHighlight highlight);
	static const char* ObjectIcon(GameObject* object);
	static const char* LightName(GameObject* object);
	static const char* ModeName(DrawMode mode);
	static DrawMode ParseMode(const std::string& value);

	int operation;
	SceneSpace space = SceneSpace::Global;
	bool center = true;
	bool gridVisible = true;
	bool locked = false;
	float flySpeed = 6.f;
	bool gizmos = true;
	bool spatialIcons = true;
	std::string findHover;
	bool icons3D = true;
	bool fade = true;
	bool outline = true;
	bool selectionWire = false;
	bool debugLines = true;
	bool vertexNormals = true;
	bool faceNormals = true;
	float iconSize = 1.f;
	float fadeSize = 12.f;
	SceneGrid grid;
	Gizmos::SnapSettings snaps;
	DrawMode mode = DrawMode::Shaded;
	// Post-processing in the Scene view. Holds the names of effects and the IDs of materials to leave out.
	bool effects = true;
	std::set<std::string> hiddenEffects;
	std::map<std::string, SceneLayer> layers;

	struct ScriptLayer
	{
		std::string icon;
		bool draws = false;
		bool showIcon = true;
		bool visible = true;
	};
	std::map<std::string, ScriptLayer> scripts;

private:
	std::filesystem::path file;
	std::string saved;
	std::string scriptAssembly;
};
