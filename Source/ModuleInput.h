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

	bool Init() override;
	std::function<bool(const char*, float, float)> chatDrop;
	UpdateStatus PreUpdate() override;
	bool CleanUp() override;

	KEY_STATE GetKey(int id) const;

	// The host reserves shortcuts for the full press, including the release frame.
	bool reservedKeys[SDL_SCANCODE_COUNT]{};
	KEY_STATE GetGameKey(int id) const;

	KEY_STATE GetMouseButton(int id) const;

	float GetMouseX() const;

	float GetMouseY() const;

	float GetMouseZ() const;

	float GetMouseXMotion() const;

	float GetMouseYMotion() const;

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
