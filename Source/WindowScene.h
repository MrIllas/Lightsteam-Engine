#pragma once
#include "Window.h"
#include "UIEditor.h"
#include "RenderTarget.h"
#include "SceneDisplay.h"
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

private:
	void RenderSpace();
	ComponentCamera* PreviewTarget();
	bool PreviewCamera(ImVec2 origin, ImVec2 size);
	RenderTarget preview;
	uint64_t pinnedCamera = 0, previewScene = 0;
	float previewWidth = 280;
	bool collapsed = false;

	void DropTarget();
	void Controls();

private:
	Application& app;
	ImVec2 windowSize;
	SceneSettings settings;
	double showFlySpeedUntil = 0;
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
