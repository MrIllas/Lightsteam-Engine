#ifndef __MODULEINPUT_H__
#define __MODULEINPUT_H__

#include "Module.h"
#include "Globals.h"
#include <functional>

#define MAX_MOUSE_BUTTONS 5

enum KEY_STATE
{
	KEY_IDLE = 0,
	KEY_DOWN,
	KEY_REPEAT,
	KEY_UP
};

class ModuleInput : public Module
{
public:
	ModuleInput(Application* app, bool startEnabled = true);
	~ModuleInput();

	bool Init();
	std::function<bool(const char*, float, float)> chatDrop;
	UpdateStatus PreUpdate();
	bool CleanUp();

	void SaveSettingsData(pugi::xml_node& save) override;

	void LoadSettingsData(pugi::xml_node& load) override;

	KEY_STATE GetKey(int id) const
	{
		return keyboard[id];
	}

	// The host reserves shortcuts for the full press, including the release frame.
	bool reservedKeys[SDL_SCANCODE_COUNT]{};
	KEY_STATE GetGameKey(int id) const
	{
		if (reservedKeys[id] || (editorSpace && id == SDL_SCANCODE_SPACE)) return KEY_IDLE;
		return keyboard[id];
	}

	KEY_STATE GetMouseButton(int id) const
	{
		return id > 0 && id <= MAX_MOUSE_BUTTONS ? mouseButtons[id - 1] : KEY_IDLE;
	}

	float GetMouseX() const
	{
		return mouseX;
	}

	float GetMouseY() const
	{
		return mouseY;
	}

	float GetMouseZ() const
	{
		return mouseZ;
	}

	float GetMouseXMotion() const
	{
		return mouseXMotion;
	}

	float GetMouseYMotion() const
	{
		return mouseYMotion;
	}

private:
	KEY_STATE* keyboard = nullptr;
	bool editorSpace = false;
	KEY_STATE mouseButtons[MAX_MOUSE_BUTTONS];
	float mouseX = 0;
	float mouseY = 0;
	float mouseZ = 0;
	float mouseXMotion = 0;
	float mouseYMotion = 0;
	// float mouse_z_motion;
};

#endif // !__MODULEINPUT_H__
