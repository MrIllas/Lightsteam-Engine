#pragma once
#include "Window.h"

#include "Globals.h"

#include <iostream>
#include <queue>

class Time;
class RenderProperties;
struct NativeWindowProperties;
class EditorProperties;
class CameraProperties;
class ResourceProperties;

class WindowConfiguration : public Window
{
public:
	WindowConfiguration(bool enabled = false);
	~WindowConfiguration();

	void Update() override;

private:
	void ApplicationHeader();
	void NativeWindowHeader();
	void InputHeader();
	void RenderingHeader();
	void EditorHeader();
	void GameHeader();
	void ActiveResourceHeader();


	void GetCaps();

private:
	ImGuiIO io;
	RenderProperties* rProps = nullptr;
	NativeWindowProperties* nativeWindowProps = nullptr;
	EditorProperties* eProps = nullptr;
	CameraProperties* cProps = nullptr;
	ResourceProperties* resProps = nullptr;

	Time* time = nullptr;

	bool vsync = false;

	/*std::string strCaps;*/
	std::vector<float> framerateQueue;
	std::vector<float> milisecondsQueue;

	std::string strCaps;

	uint64 ram;
	uint64 cpuCount;
	uint64 cache;
	uint64 VRamBudget;
	uint64 VRamCurrentUsage;
	uint64 VRamAvailable;
	uint64 VRamReserve;
};

