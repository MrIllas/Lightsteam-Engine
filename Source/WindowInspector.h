#pragma once
#include "Window.h"

class GameObject;
struct SceneProperties;


class WindowInspector : public Window
{
public:
	WindowInspector(bool enabled = false);
	~WindowInspector() override;

	void Start() override;

	void Update() override;

private:
	GameObject* IterateGameObject(GameObject* go);

private:
	SceneProperties* sceneInstance = nullptr;
};

