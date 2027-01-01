#pragma once

#include "Tools/NlohmannUtilities.h"

enum CO_TYPE
{
	NONE,
	TRANSFORM,
	MESH_RENDERER,
	RETIRED_MATERIAL, // Old scenes stored a Material component. The value stays reserved.
	CAMERA,
	TESTING,
	SCRIPT,
	COLLIDERS,
	LIGHT,
	RIGIDBODY,
	CHARACTER_CONTROLLER,
	JOINTS,
	UI_CANVAS,
	UI_CANVASSCALER,
	UI_RECTTRANSFORM,
	UI_CANVASGROUP,
	UI_RECTMASK,
	UI_MASK,
	UI_IMAGE,
	UI_TEXT,
	UI_SHAPE,
	UI_OUTLINE,
	UI_SHADOW,
	UI_GRADIENT,
	UI_BUTTON,
	UI_TOGGLE,
	UI_TOGGLEGROUP,
	UI_SLIDER,
	UI_PROGRESSBAR,
	UI_SCROLLBAR,
	UI_SCROLLVIEW,
	UI_INPUTFIELD,
	UI_DROPDOWN,
	UI_TOOLTIP,
	UI_DRAGGABLE,
	UI_DROPTARGET,
	UI_LAYOUTGROUP,
	UI_GRIDLAYOUTGROUP,
	UI_LAYOUTELEMENT,
	UI_CONTENTSIZEFITTER,
	UI_ASPECTRATIOFITTER,
	UI_SAFEAREA,
	UI_BILLBOARD,
	UI_WORLDANCHOR,
	UI_UISURFACE,
	UI_DISTANCESCALER,
	UI_LISTVIEW,
	AUDIO_SOURCE,
	AUDIO_LISTENER,
	MUSIC_PLAYER,
	ANIMATOR,
	DIRECTOR,
	PARTICLE_EMITTER,
	REFLECTION_PROBE,
	LAST
};

const char* ComponentTypeToString(CO_TYPE type);

class GameObject;

class Component
{
public:
	Component(GameObject* owner, std::string uuid);
	virtual ~Component();

	virtual void Init();
	virtual void Update();

	virtual void UpdateGUI();

	void Enable();
	void Disable();

	nlohmann::ordered_json Save();
	void Load(nlohmann::JsonData data);

protected:
	virtual nlohmann::ordered_json SaveUnique(nlohmann::JsonData data);
	virtual void LoadUnique(nlohmann::JsonData data);

public:
	std::string uuid;
	CO_TYPE type;
	bool active;
	bool deleteQueue;

	GameObject* owner = nullptr;
};
