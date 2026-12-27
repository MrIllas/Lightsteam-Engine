#pragma once
#include "Window.h"
#include "UIEditor.h"
#include "RenderTarget.h"
#include "SceneDisplay.h"
#include "SceneGizmos.h"
#include "SceneToolbar.h"
#include "SceneTransform.h"
#include "SceneNavigation.h"

struct CameraProperties;
struct SceneProperties;
struct EditorProperties;
struct ResourceProperties;

class Application;

class WindowScene : public Window
{
public:
	explicit WindowScene(Application& application, bool enabled = false);
	~WindowScene();

	void Update() override;

	void Start() override;

private:
	void RenderSpace();
	bool PreviewCamera(ImVec2 origin, ImVec2 size);
	RenderTarget preview;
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
	uint64_t pickScene = 0, pickRevision = 0;
	bool pickToggle = false;
	SceneNavigation navigation;
	SceneTransform transform;
	UIEditor::SceneTool uiTool;

	CameraProperties* camInstance = nullptr;
	SceneProperties* sceneInstance = nullptr;
	EditorProperties* editorInstance = nullptr;
	ResourceProperties* resourceInstance = nullptr;
};
