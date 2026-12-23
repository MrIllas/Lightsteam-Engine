#pragma once
#include "Window.h"
#include "Renderer.h"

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
	void DrawPhysics();

private:
	Application& app;
	ImVec2 windowSize;
	bool showColliders = false;

	CameraProperties* camInstance = nullptr;
	SceneProperties* sceneInstance = nullptr;
	EditorProperties* editorInstance = nullptr;
	ResourceProperties* resourceInstance = nullptr;
};
