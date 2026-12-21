#pragma once
#include <array>
#include "Window.h"

#include "Globals.h"

#include <iostream>
#include <queue>

struct Time;
struct RenderProperties;
struct NativeWindowProperties;
struct EditorProperties;
struct CameraProperties;
struct ResourceProperties;

class WindowConfiguration : public Window
{
public:
	WindowConfiguration(bool enabled = false);
	~WindowConfiguration();

	void Update() override;
	static void DrawFrameLimit(Time& settings);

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
	RenderProperties* rProps = nullptr;
	NativeWindowProperties* nativeWindowProps = nullptr;
	EditorProperties* eProps = nullptr;
	CameraProperties* cProps = nullptr;
	ResourceProperties* resProps = nullptr;

	Time* time = nullptr;

	static constexpr int historySize = 100;
	int historyPosition = 0;
	std::array<float, historySize> framerateQueue{};
	std::array<float, historySize> millisecondsQueue{};

	std::string strCaps;

	uint64 ram;
	uint64 cpuCount;
	uint64 cache;
	uint64 VRamBudget;
	uint64 VRamCurrentUsage;
	uint64 VRamAvailable;
	uint64 VRamReserve;
};

