#include "Component.h"
#include "ComponentScript.h"

#include "GameObject.h"

Component::Component(GameObject* owner, std::string uuid)
{
	this->owner = owner;
	this->uuid = uuid;
	active = true;
	type = CO_TYPE::NONE;
	deleteQueue = false;
}

Component::~Component()
{
}

void Component::Init()
{
}

void Component::Update()
{
}

void Component::UpdateGUI()
{
}

void Component::Enable()
{
	active = true;
}

void Component::Disable()
{
	active = false;
}

#pragma region Save/Load

nlohmann::ordered_json Component::Save()
{
	nlohmann::JsonData data;

	data.SetInt("Type", (int)type);
	data.SetString("UUID", uuid);
	data.SetBool("Active", active);

	return SaveUnique(data);
}

nlohmann::ordered_json Component::SaveUnique(nlohmann::JsonData data)
{
	return data.data;
}

void Component::Load(nlohmann::JsonData data)
{
	this->type = (CO_TYPE)data.GetInt("Type");
	this->uuid = data.GetString("UUID");
	this->active = data.GetBool("Active");

	LoadUnique(data);
}

void Component::LoadUnique(nlohmann::JsonData data)
{
}

#pragma endregion Save& Load

const char* ComponentTypeToString(CO_TYPE type)
{
	switch (type)
	{
		case TRANSFORM:
			return "Transform";
		case MESH_RENDERER:
			return "Mesh Renderer";
		case CAMERA:
			return "Camera";
		case TESTING:
			return "Testing";
		case SCRIPT:
			return "Script";
		case COLLIDERS:
			return "Colliders";
		case LIGHT:
			return "Light";
		case REFLECTION_PROBE:
			return "Reflection Probe";
		case RIGIDBODY:
			return "Rigidbody";
		case CHARACTER_CONTROLLER:
			return "Character Controller";
		case JOINTS:
			return "Joints";
		case AUDIO_SOURCE:
			return "AudioSource";
		case AUDIO_LISTENER:
			return "AudioListener";
		case MUSIC_PLAYER:
			return "MusicPlayer";
		case ANIMATOR:
			return "Animator";
		case DIRECTOR:
			return "Director";
		case PARTICLE_EMITTER:
			return "Particle Emitter";
		case UI_CANVAS:
			return "Canvas";
		case UI_CANVASSCALER:
			return "CanvasScaler";
		case UI_RECTTRANSFORM:
			return "RectTransform";
		case UI_CANVASGROUP:
			return "CanvasGroup";
		case UI_RECTMASK:
			return "RectMask";
		case UI_MASK:
			return "Mask";
		case UI_IMAGE:
			return "Image";
		case UI_TEXT:
			return "Text";
		case UI_SHAPE:
			return "Shape";
		case UI_OUTLINE:
			return "Outline";
		case UI_SHADOW:
			return "Shadow";
		case UI_GRADIENT:
			return "Gradient";
		case UI_BUTTON:
			return "Button";
		case UI_TOGGLE:
			return "Toggle";
		case UI_TOGGLEGROUP:
			return "ToggleGroup";
		case UI_SLIDER:
			return "Slider";
		case UI_PROGRESSBAR:
			return "ProgressBar";
		case UI_SCROLLBAR:
			return "Scrollbar";
		case UI_SCROLLVIEW:
			return "ScrollView";
		case UI_INPUTFIELD:
			return "InputField";
		case UI_DROPDOWN:
			return "Dropdown";
		case UI_TOOLTIP:
			return "Tooltip";
		case UI_DRAGGABLE:
			return "Draggable";
		case UI_DROPTARGET:
			return "DropTarget";
		case UI_LAYOUTGROUP:
			return "LayoutGroup";
		case UI_GRIDLAYOUTGROUP:
			return "GridLayoutGroup";
		case UI_LAYOUTELEMENT:
			return "LayoutElement";
		case UI_CONTENTSIZEFITTER:
			return "ContentSizeFitter";
		case UI_ASPECTRATIOFITTER:
			return "AspectRatioFitter";
		case UI_SAFEAREA:
			return "SafeArea";
		case UI_BILLBOARD:
			return "Billboard";
		case UI_WORLDANCHOR:
			return "WorldAnchor";
		case UI_UISURFACE:
			return "UISurface";
		case UI_DISTANCESCALER:
			return "DistanceScaler";
		case UI_LISTVIEW:
			return "ListView";
		default:
			return "Unknown";
	}
}

ComponentScript::ComponentScript(GameObject* owner, std::string id) : Component(owner, id)
{
	type = SCRIPT;
}

nlohmann::ordered_json ComponentScript::SaveUnique(nlohmann::JsonData data)
{
	data.data["Entries"] = entries;
	return data.data;
}

void ComponentScript::LoadUnique(nlohmann::JsonData data)
{
	data.data.at("Entries").get_to(entries);
}
