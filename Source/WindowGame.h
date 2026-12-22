#pragma once
#include "Window.h"

struct CameraProperties;
class ComponentCamera;

class WindowGame : public Window
{
public:
	WindowGame(bool enabled = false);
	~WindowGame();

	void Start() override;

	void Update() override;

	ImRect VisibleViewport() const { return visibleViewport; }

private:
	void Resize();
	void RenderSpace();

	void LookForCamera();

private:
	ImRect visibleViewport{};
	ImVec2 windowSize;

	CameraProperties* camInstance = nullptr;
	
	ComponentCamera* mainCamera = nullptr;
};

