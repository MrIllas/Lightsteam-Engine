#pragma once
#include "Window.h"
#include <functional>

struct CameraProperties;
class Application;
class GameObject;

class WindowGame : public Window
{
public:
	explicit WindowGame(Application& app, bool enabled = false);
	~WindowGame();

	void Start() override;

	void Update() override;

	ImRect VisibleViewport() const { return visibleViewport; }
	std::function<void(GameObject*)> revealCamera;

private:
	void RenderSpace();
	void DrawCameraSetup();
	void CameraActions(GameObject& root);
	Application& app;
	ImRect visibleViewport{};
	ImVec2 windowSize;

	CameraProperties* camInstance = nullptr;

	bool bound = false;
	int preset = 1, custom[2] = {1920, 1080};
	ImVec2 resolution{};
};
