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
	
	ModuleInput(Application* app, bool start_enabled = true);
	~ModuleInput();

	bool Init();
	std::function<bool(const char*,float,float)> chatDrop;
	UpdateStatus PreUpdate();
	bool CleanUp();

	void SaveSettingsData(pugi::xml_node& save) override;

	void LoadSettingsData(pugi::xml_node& load) override;

	KEY_STATE GetKey(int id) const
	{
		return keyboard[id];
	}

	// Shift + Space maximizes editor panels, so a game running in the editor does not receive it.
	KEY_STATE GetGameKey(int id) const
	{
		return editorSpace && id == SDL_SCANCODE_SPACE ? KEY_IDLE : keyboard[id];
	}

	KEY_STATE GetMouseButton(int id) const
	{
		return id > 0 && id <= MAX_MOUSE_BUTTONS ? mouse_buttons[id - 1] : KEY_IDLE;
	}

	float GetMouseX() const
	{
		return mouse_x;
	}

	float GetMouseY() const
	{
		return mouse_y;
	}

	float GetMouseZ() const
	{
		return mouse_z;
	}

	float GetMouseXMotion() const
	{
		return mouse_x_motion;
	}

	float GetMouseYMotion() const
	{
		return mouse_y_motion;
	}
private:
	KEY_STATE* keyboard = nullptr;
	bool editorSpace = false;
	KEY_STATE mouse_buttons[MAX_MOUSE_BUTTONS];
	float mouse_x = 0;
	float mouse_y = 0;
	float mouse_z = 0;
	float mouse_x_motion = 0;
	float mouse_y_motion = 0;
	//float mouse_z_motion;
};

#endif // !__MODULEINPUT_H__
