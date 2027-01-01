#include "ModuleUI.h"
#include "Application.h"
#include "ModuleInput.h"
#include "ScriptRuntime.h"
#include "ModuleRenderer3D.h"
#include "ModuleFileSystem.h"

#include "imgui.h"
#include "ImGui\imgui_impl_sdl3.h"

#include "MeshImporter.h"

#include "NativeWindow/NativeWindowProperties.h"

constexpr int MAX_KEYS = SDL_SCANCODE_COUNT;

ModuleInput::ModuleInput(Application* app, bool startEnabled) : Module(app, startEnabled)
{
	name = "Input";
	keyboard = new KEY_STATE[MAX_KEYS];
	memset(keyboard, KEY_IDLE, sizeof(KEY_STATE) * MAX_KEYS);
	memset(mouseButtons, KEY_IDLE, sizeof(KEY_STATE) * MAX_MOUSE_BUTTONS);
}

// Destructor
ModuleInput::~ModuleInput()
{
	delete[] keyboard;
}

// Called before render is available
bool ModuleInput::Init()
{
	bool ret = true;

	if (!SDL_InitSubSystem(SDL_INIT_EVENTS))
	{
		LOG(LOG_TYPE::ERRO, "SDL_EVENTS could not initialize! SDL_Error: %s\n", SDL_GetError());
		ret = false;
	}
	else
	{
		LOG(LOG_TYPE::ENGINE, "INIT: SDL input event system.");
	}

	return ret;
}

// Called every draw update
UpdateStatus ModuleInput::PreUpdate()
{
	if (app->Offscreen())
	{
		if (!Scripts::syntheticInput)
			return UPDATE_CONTINUE;
		uint8_t keys[MAX_KEYS]{}, buttons[MAX_MOUSE_BUTTONS + 1]{};
		Scripts::ReadSyntheticInput(keys, buttons, mouseZ);
		for (int i = 0; i < MAX_KEYS; ++i)
			keyboard[i] = KEY_STATE(keys[i]);
		for (int i = 0; i < MAX_MOUSE_BUTTONS; ++i)
			mouseButtons[i] = KEY_STATE(buttons[i + 1]);
		return UPDATE_CONTINUE;
	}
	SDL_PumpEvents();

	const bool* keys = SDL_GetKeyboardState(nullptr);

	for (int i = 0; i < MAX_KEYS; ++i)
	{
		if (keys[i])
		{
			if (keyboard[i] == KEY_IDLE || keyboard[i] == KEY_UP)
			{
				keyboard[i] = KEY_DOWN;
			}
			else
			{
				keyboard[i] = KEY_REPEAT;
			}
		}
		else
		{
			if (keyboard[i] == KEY_REPEAT || keyboard[i] == KEY_DOWN)
			{
				keyboard[i] = KEY_UP;
			}
			else
			{
				keyboard[i] = KEY_IDLE;
			}
		}
	}

	// Reserve the key until its next press, including the frame that releases it.
	if (keyboard[SDL_SCANCODE_SPACE] == KEY_DOWN)
	{
		editorSpace = app->editor && (keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL]);
	}

	SDL_MouseButtonFlags buttons = SDL_GetMouseState(&mouseX, &mouseY);

	mouseZ = 0;

	for (int i = 0; i < MAX_MOUSE_BUTTONS; ++i)
	{
		if (buttons & SDL_BUTTON_MASK(i + 1))
		{
			if (mouseButtons[i] == KEY_IDLE || mouseButtons[i] == KEY_UP)
			{
				mouseButtons[i] = KEY_DOWN;
			}
			else
			{
				mouseButtons[i] = KEY_REPEAT;
			}
		}
		else
		{
			if (mouseButtons[i] == KEY_REPEAT || mouseButtons[i] == KEY_DOWN)
			{
				mouseButtons[i] = KEY_UP;
			}
			else
			{
				mouseButtons[i] = KEY_IDLE;
			}
		}
	}

	mouseXMotion = mouseYMotion = 0;

	bool quit = false;
	const SDL_WindowID mainWindow = SDL_GetWindowID(NativeWindowProperties::Instance()->window);
	SDL_Event e;
	while (SDL_PollEvent(&e))
	{
		if (ImGui::GetCurrentContext())
			ImGui_ImplSDL3_ProcessEvent(&e);
		if (app->ui)
			app->ui->Handle(e);

		switch (e.type)
		{
			case SDL_EVENT_MOUSE_WHEEL:
				mouseZ += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
				break;
			case SDL_EVENT_MOUSE_MOTION:
				mouseX = e.motion.x;
				mouseY = e.motion.y;
				mouseXMotion += e.motion.xrel;
				mouseYMotion += e.motion.yrel;
				break;
			case SDL_EVENT_QUIT:
				quit = true;
				break;
			case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
				if (e.window.windowID == mainWindow)
					quit = true;
				break;
			case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
				if (e.window.windowID == mainWindow)
				{
					app->renderer3D->OnResize(e.window.data1, e.window.data2);
				}
				break;
			case SDL_EVENT_DROP_FILE:
				if (app->editor && e.drop.data)
				{
					float x = 0, y = 0;
					SDL_GetGlobalMouseState(&x, &y);
					if (!chatDrop || !chatDrop(e.drop.data, x, y))
						app->fileSystem->DragAndDrop(e.drop.data);
				}
				break;
		}
	}

	if (quit)
	{
		app->StopEngine();
	}

	return UPDATE_CONTINUE;
}

// Called before quitting
bool ModuleInput::CleanUp()
{
	LOG(LOG_TYPE::ENGINE, "Quitting SDL input event subsystem");
	SDL_QuitSubSystem(SDL_INIT_EVENTS);
	return true;
}

KEY_STATE ModuleInput::GetKey(int id) const
{
	return keyboard[id];
}

KEY_STATE ModuleInput::GetGameKey(int id) const
{
	if (reservedKeys[id] || (editorSpace && id == SDL_SCANCODE_SPACE))
		return KEY_IDLE;
	return keyboard[id];
}

KEY_STATE ModuleInput::GetMouseButton(int id) const
{
	return id > 0 && id <= MAX_MOUSE_BUTTONS ? mouseButtons[id - 1] : KEY_IDLE;
}

float ModuleInput::GetMouseX() const
{
	return mouseX;
}

float ModuleInput::GetMouseY() const
{
	return mouseY;
}

float ModuleInput::GetMouseZ() const
{
	return mouseZ;
}

float ModuleInput::GetMouseXMotion() const
{
	return mouseXMotion;
}

float ModuleInput::GetMouseYMotion() const
{
	return mouseYMotion;
}
