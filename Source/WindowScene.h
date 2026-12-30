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

	void Update() override;
	void Start() override;
	void Deactivate();
	bool Manipulating() const;
	ImRect SelectionBounds(const std::vector<GameObject*>& objects) const;
	SceneFind find;
	ImVec2 gameResolution{960, 540};
	// Room taken by Ember Chat on the right and the Library at the bottom.
	ImVec2 inset;
	// Room for Ember's mascots at the end of the toolbar.
	float toolbarReserve = 0;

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
	bool DrawTasks(ImVec2 origin, ImVec2 size, bool input, float& reserved);
	bool tasksOpen = false;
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
