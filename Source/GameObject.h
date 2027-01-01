#pragma once

#include "Globals.h"

#include "Component.h"

#include <vector>
#include <map>
#include <memory>

#include <typeinfo>

class GameObject
{
public:
	GameObject(std::string name = "Spatial Node", bool spatial = true);
	~GameObject();

	void Init();
	void Update();

	Component* CreateComponent(CO_TYPE type);
	void DeleteComponent(CO_TYPE type);

	Component* GetComponent(CO_TYPE type);
	template<class T> std::vector<T*> GetComponentsInChildrens(CO_TYPE type)
	{
		std::vector<T*> toReturn;

		for (GameObject* child : children)
		{
			if (T* component = child->GetComponent<T>(type))
				toReturn.push_back(component);
		}

		return toReturn;
	}

	template<class T> T* GetComponent(CO_TYPE type)
	{
		return static_cast<T*>(GetComponent(type));
	}

	void AddChildren(GameObject* go);
	void RemoveChildren(GameObject* go);
	void SetParent(GameObject* go);

	bool HasChildren();
	GameObject* FindById(const std::string& id, bool activeOnly = false);

	void DeleteGameObject();

	nlohmann::ordered_json Save();
	void Load(nlohmann::JsonData data);

public:
	std::string name;
	std::string uuid;
	bool selected;
	nlohmann::ordered_json prefab;
	nlohmann::ordered_json editorData;
	bool active = true;
	int layer = 0;
	// The scene's ambient light in sRGB. Only the root object uses it.
	float3 ambient = {0.35f, 0.37f, 0.42f};
	std::unique_ptr<class LightProbeGrid> lightProbes;
	std::shared_ptr<class DynamicIrradiance> dynamicIrradiance;
	std::string lighting;
	std::string postProcessing;

	std::map<CO_TYPE, Component*> components;

	std::vector<GameObject*> children;
	GameObject* parent = nullptr;

private:
	bool CheckParentsOfParent(GameObject* go, GameObject* checkGO);

	// Operator
	bool operator==(const GameObject& other) const;
};
