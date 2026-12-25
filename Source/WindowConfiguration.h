#pragma once
#include <array>
#include "WindowSettings.h"
#include "EmberOptimizerPanel.h"
#include "EmberSettings.h"
#include "EmberSkillUI.h"
#include "EmberUsagePanel.h"

#include "Globals.h"

struct Time;
struct RenderProperties;
struct NativeWindowProperties;
struct EditorProperties;
struct CameraProperties;
struct ResourceProperties;

class WindowConfiguration : public WindowSettings
{
public:
	explicit WindowConfiguration(ModuleAI& ai, bool enabled = false);
	void OpenEmber() { OpenCategory("General"); }
	EmberOptimizerPanel optimization;
	static void DrawFrameLimit(Time& settings);

private:
	EmberSettings ember;
	EmberUsagePanel usage;
	Ember::SkillSettings skills;
	void DrawHistory();
	void DrawTheme();
	void DrawCamera();
	void DrawResources();

	void GetCaps();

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
	uint64 vRamBudget;
	uint64 vRamCurrentUsage;
	uint64 vRamAvailable;
	uint64 vRamReserve;
};
