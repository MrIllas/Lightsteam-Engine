#pragma once
#include "Window.h"
#include "Renderer.h"

struct CameraProperties;
struct SceneProperties;
struct EditorProperties;
struct ResourceProperties;

class Camera;
class GameObject;

class WindowScene : public Window
{
public:
	WindowScene(bool enabled = false);
	~WindowScene();

	void Update() override;

	void Start() override;

private:
	void RenderSpace();
	void Guizmo(Camera& cam, GameObject* go);

	void DropTarget();

private:
	ImVec2 windowSize;

	CameraProperties* camInstance = nullptr;
	SceneProperties* sceneInstance = nullptr;
	EditorProperties* editorInstance = nullptr;
	ResourceProperties* resourceInstance = nullptr;
};

