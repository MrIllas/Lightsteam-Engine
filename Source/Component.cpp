#include "Component.h"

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
		case TRANSFORM: return "Transform";
		case MESH_RENDERER: return "Mesh Renderer";
		case CAMERA: return "Camera";
		case TESTING: return "Testing";
		case SCRIPT: return "Script";
		case COLLIDERS: return "Colliders";
		case LIGHT: return "Light";
		case RIGIDBODY: return "Rigidbody";
		case CHARACTER_CONTROLLER: return "Character Controller";
		case JOINTS: return "Joints";
		default: return "Unknown";
	}
}
