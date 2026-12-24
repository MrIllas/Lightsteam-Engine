#pragma once
#include "Window.h"
#include "MaterialEditor.h"

class GameObject;
struct GameConfig;
struct SceneProperties;


class WindowInspector : public Window
{
	friend struct EmberCapture;
	GameObject* previewObject = nullptr;
public:
	explicit WindowInspector(const GameConfig& config);
	~WindowInspector() override;

	void Start() override;

	void Update() override;
	void DrawOptions() override;

	bool showDebug = false;

private:
	SceneProperties* sceneInstance = nullptr;
	const GameConfig& config;
	bool expandDebug = true;
	MaterialEditor materials;
};
