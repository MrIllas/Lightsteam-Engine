#pragma once

#include "JsonUtils.h"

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
