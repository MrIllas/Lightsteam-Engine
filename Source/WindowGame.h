#pragma once
#include "Window.h"

struct CameraProperties;
class CompCamera;

class WindowGame : public Window
{
public:
	WindowGame(bool enabled = false);
	~WindowGame();

	void Start() override;

	void Update() override;

private:
	void Resize();
	void RenderSpace();

	void LookForCamera();

private:
	ImVec2 windowSize;

	CameraProperties* camInstance = nullptr;
	
	CompCamera* mainCamera = nullptr;
	int cameraID;
};

