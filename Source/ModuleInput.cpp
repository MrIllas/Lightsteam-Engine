#include "Application.h"
#include "ModuleInput.h"
#include "ModuleRenderer3D.h"
#include "ModuleFileSystem.h"

#include "imgui.h"
#include "ImGui\imgui_impl_sdl3.h"

#include "MeshImporter.h"

#include "NativeWindow/NativeWindowProperties.h"

constexpr int MAX_KEYS = SDL_SCANCODE_COUNT;

ModuleInput::ModuleInput(Application* app, bool start_enabled) : Module(app, start_enabled)
{
	name = "Input";
	keyboard = new KEY_STATE[MAX_KEYS];
	memset(keyboard, KEY_IDLE, sizeof(KEY_STATE) * MAX_KEYS);
	memset(mouse_buttons, KEY_IDLE, sizeof(KEY_STATE) * MAX_MOUSE_BUTTONS);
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
	SDL_PumpEvents();

	const bool* keys = SDL_GetKeyboardState(nullptr);
	
	for(int i = 0; i < MAX_KEYS; ++i)
	{
		if (keys[i])
		{
			if(keyboard[i] == KEY_IDLE || keyboard[i] == KEY_UP)
				keyboard[i] = KEY_DOWN;
			else
				keyboard[i] = KEY_REPEAT;
		}
		else
		{
			if(keyboard[i] == KEY_REPEAT || keyboard[i] == KEY_DOWN)
				keyboard[i] = KEY_UP;
			else
				keyboard[i] = KEY_IDLE;
		}
	}

	// Reserve the key until its next press, including the frame that releases it.
	if (keyboard[SDL_SCANCODE_SPACE] == KEY_DOWN)
		editorSpace = App->editor && (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]);

	SDL_MouseButtonFlags buttons = SDL_GetMouseState(&mouse_x, &mouse_y);

	mouse_z = 0;

	for(int i = 0; i < MAX_MOUSE_BUTTONS; ++i)
	{
		if(buttons & SDL_BUTTON_MASK(i + 1))
		{
			if(mouse_buttons[i] == KEY_IDLE || mouse_buttons[i] == KEY_UP)
				mouse_buttons[i] = KEY_DOWN;
			else
				mouse_buttons[i] = KEY_REPEAT;
		}
		else
		{
			if(mouse_buttons[i] == KEY_REPEAT || mouse_buttons[i] == KEY_DOWN)
				mouse_buttons[i] = KEY_UP;
			else
				mouse_buttons[i] = KEY_IDLE;
		}
	}

	mouse_x_motion = mouse_y_motion = 0;

	bool quit = false;
	const SDL_WindowID mainWindow = SDL_GetWindowID(NativeWindowProperties::Instance()->window);
	SDL_Event e;
	while(SDL_PollEvent(&e))
	{
		if (ImGui::GetCurrentContext()) ImGui_ImplSDL3_ProcessEvent(&e);

		switch(e.type)
		{
			case SDL_EVENT_MOUSE_WHEEL:
				mouse_z += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
				break;
			case SDL_EVENT_MOUSE_MOTION:
				mouse_x = e.motion.x;
				mouse_y = e.motion.y;
				mouse_x_motion += e.motion.xrel;
				mouse_y_motion += e.motion.yrel;
				break;
			case SDL_EVENT_QUIT:
				quit = true;
				break;
			case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
				if (e.window.windowID == mainWindow) quit = true;
				break;
			case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
				if (e.window.windowID == mainWindow)
					App->renderer3D->OnResize(e.window.data1, e.window.data2);
				break;
			case SDL_EVENT_DROP_FILE:
				if (App->editor && e.drop.data) {
					float x=0,y=0;
					SDL_GetGlobalMouseState(&x,&y);
					if (!chatDrop || !chatDrop(e.drop.data,x,y)) App->fileSystem->DragAndDrop(e.drop.data);
				}
				break;
		}
	}

	if (quit)
		App->StopEngine();

	return UPDATE_CONTINUE;
}

// Called before quitting
bool ModuleInput::CleanUp()
{
	LOG(LOG_TYPE::ENGINE, "Quitting SDL input event subsystem");
	SDL_QuitSubSystem(SDL_INIT_EVENTS);
	return true;
}

#pragma region Save/Load Settings

void ModuleInput::LoadSettingsData(pugi::xml_node& load)
{

}

void ModuleInput::SaveSettingsData(pugi::xml_node& save)
{

}

#pragma endregion Save & Load of Settings
