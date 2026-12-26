#pragma once
#include "Window.h"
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
	SceneNavigation navigation;
	SceneTransform transform;

	CameraProperties* camInstance = nullptr;
	SceneProperties* sceneInstance = nullptr;
	EditorProperties* editorInstance = nullptr;
	ResourceProperties* resourceInstance = nullptr;
};
