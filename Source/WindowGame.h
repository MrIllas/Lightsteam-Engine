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

	bool Backdrop() const override { return true; }
	void Update() override;
	void DrawSettings();
	void OpenSettings() { openSettings = true; }
	// Call it once per frame, outside other windows.
	void DrawSettingsPopup();
	ImVec2 PrepareView(ImVec2 room, bool render);

	ImVec2 Resolution() const { return resolution; }
	ImVec2 DisplaySize() const { return windowSize; }
	ImRect VisibleViewport() const { return visibleViewport; }
	std::function<void(GameObject*)> revealCamera;
	// The space that the docked panels, Ember Chat and the Library leave.
	ImRect area;

private:
	void RenderSpace();
	void DrawCameraSetup();
	void CameraActions(GameObject& root);
	Application& app;
	ImRect visibleViewport{};
	ImVec2 windowSize;

	CameraProperties* camInstance = nullptr;

	bool bound = false;
	bool openSettings = false;
	int preset = 0, custom[2] = {1920, 1080};
	ImVec2 resolution{};
};
