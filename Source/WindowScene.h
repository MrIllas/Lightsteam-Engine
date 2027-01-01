#pragma once
#include "Window.h"
#include "UIEditor.h"
#include "RenderTarget.h"
#include "SceneDisplay.h"
#include "SceneFind.h"
#include "SceneGizmos.h"
#include "SceneToolbar.h"
#include "SceneTransform.h"
#include "SceneNavigation.h"
#include "SceneSelection.h"

struct CameraProperties;
struct SceneProperties;
struct EditorProperties;
struct ResourceProperties;

class Application;
class ComponentCamera;

class WindowScene : public Window
{
	friend class CommandPalette;

public:
	explicit WindowScene(Application& application, bool enabled = false);
	~WindowScene();

	bool Backdrop() const override;
	void Update() override;
	void Start() override;
	void Deactivate();
	// Keep the existing XML key for project settings compatibility.
	const char* SettingsKey() const override { return "Scene"; }
	bool Manipulating() const;
	ImRect SelectionBounds(const std::vector<GameObject*>& objects) const;
	SceneFind find;
	ImVec2 gameResolution{960, 540};
	// The space that the docked panels, Ember Chat and the Library leave.
	ImRect area;
	// Height of the open task list over the bottom right corner.
	float taskListHeight = 0;

private:
	struct CameraPreview
	{
		uint64_t pinned = 0, generation = 0;
		float width = 280;
		bool collapsed = false;
	};

	void UpdateDragPause();
	void RenderSpace();
	void SelectionActions(bool input, bool shortcuts);
	ComponentCamera* PreviewTarget(CameraPreview& state);
	bool PreviewCamera(ImVec2 origin, ImVec2 size);
	RenderTarget preview;
	CameraPreview editPreview, livePreview;

	void DropTarget();
	void Controls();

private:
	Application& app;
	ImVec2 windowSize;
	SceneSettings settings;
	double showFlySpeedUntil = 0;
	bool pausedByDrag = false;
	SceneToolbar toolbar;
	SceneGizmos gizmos;
	SceneDisplay display{settings};
	SceneSelection selection;
	SceneNavigation navigation;
	SceneTransform transform;
	UIEditor::SceneTool uiTool;

	CameraProperties* camInstance = nullptr;
	SceneProperties* sceneInstance = nullptr;
	EditorProperties* editorInstance = nullptr;
	ResourceProperties* resourceInstance = nullptr;
};
