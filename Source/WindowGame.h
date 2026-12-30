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
	void DrawSettings();
	ImVec2 PrepareView(ImVec2 room, bool render);

	ImVec2 Resolution() const { return resolution; }
	ImVec2 DisplaySize() const { return windowSize; }
	ImRect VisibleViewport() const { return visibleViewport; }
	std::function<void(GameObject*)> revealCamera;
	// Room taken by Ember Chat on the right and the Library at the bottom.
	ImVec2 inset;

private:
	void RenderSpace();
	void DrawCameraSetup();
	void CameraActions(GameObject& root);
	Application& app;
	ImRect visibleViewport{};
	ImVec2 windowSize;

	CameraProperties* camInstance = nullptr;

	bool bound = false;
	int preset = 0, custom[2] = {1920, 1080};
	ImVec2 resolution{};
};
