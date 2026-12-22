#pragma once
#include "Window.h"

class GameObject;
struct GameConfig;
struct SceneProperties;


class WindowInspector : public Window
{
public:
	explicit WindowInspector(const GameConfig& config);
	~WindowInspector() override;

	void Start() override;

	void Update() override;
	void DrawOptions() override;

	bool showDebug = false;

private:
	GameObject* IterateGameObject(GameObject* go);

private:
	SceneProperties* sceneInstance = nullptr;
	const GameConfig& config;
	bool expandDebug = true;
};

