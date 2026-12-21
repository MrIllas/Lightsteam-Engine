#pragma once

#include <string>
#include "../Module.h"
#include "WindowPlacement.h"
#include <SDL3/SDL.h>

struct NativeWindowProperties;

class ModuleNativeWindow : public Module
{
public:
	ModuleNativeWindow(Application* app, bool start_enabled = true);

	virtual ~ModuleNativeWindow();

	bool Init();
	bool CleanUp();

	UpdateStatus PreUpdate();

	void SetTitle(const char* title);

	void SaveSettingsData(pugi::xml_node& save) override;

	void LoadSettingsData(pugi::xml_node& load) override;

private:
	WindowPlacement placement{1600, 900};
	NativeWindowProperties* nativeWindowProps = nullptr;

};
