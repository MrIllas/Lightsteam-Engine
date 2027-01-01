#include "GameObject.h"
#include "BakedLighting.h"
#include "Prefabs.h"
#include "AudioTypes.h"
#include "ComponentUI.h"
#include "ComponentAnimator.h"
#include "ComponentDirector.h"
#include "ComponentParticleEmitter.h"

#include "ComponentTransform.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTexture.h"
#include "ComponentCamera.h"
#include "ComponentScript.h"
#include "ComponentCharacterController.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentRigidbody.h"
#include "ComponentLight.h"
#include "ComponentReflectionProbe.h"

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_sdl3.h"

#include "ProjectManager.h"
#include "LSUUID.h"

GameObject::GameObject(std::string name, bool spatial)
{
	this->name = name;
	this->uuid = LS_UUID::Generate();
	selected = false;

	if (spatial)
		CreateComponent(CO_TYPE::TRANSFORM);
}

GameObject::~GameObject()
{
	// Delete Children
	for (int i = 0; i < children.size(); ++i)
	{
		if (children[i] != nullptr)
		{
			RELEASE(children[i]);
		}
	}
	children.clear();

	// Delete Component
	for (const std::pair<const CO_TYPE, Component*>& component : components)
	{
		if (component.second != nullptr)
		{
			RELEASE(components[component.first]);
		}
	}
	components.clear();
}

void GameObject::Init()
{
	if (components.empty())
		return;

	for (const std::pair<const CO_TYPE, Component*>& component : components)
	{
		if (component.second->active)
		{
			component.second->Init();
		}
	}
}

void GameObject::Update()
{
	if (components.empty())
		return;

	for (const std::pair<const CO_TYPE, Component*>& component : components)
	{
		if (component.second->active)
		{
			component.second->Update();
		}
	}
}

Component* GameObject::CreateComponent(CO_TYPE type)
{
	if (GetComponent(type) != nullptr)
	{
		LOG(LOG_TYPE::ATTENTION, "A component of type %s already exists in %s !", std::to_string(type).c_str(), name.c_str());
		return nullptr;
	}

	Component* toReturn = nullptr;

	switch (type)
	{
		case TRANSFORM:
			toReturn = new ComponentTransform(this, LS_UUID::Generate());
			break;
		case MESH_RENDERER:
			toReturn = new ComponentMeshRenderer(this, LS_UUID::Generate());
			break;
		case DIRECTOR:
			toReturn = new ComponentDirector(this, LS_UUID::Generate());
			break;
		case PARTICLE_EMITTER:
			toReturn = new ComponentParticleEmitter(this, LS_UUID::Generate());
			break;
		case ANIMATOR:
			toReturn = new ComponentAnimator(this, LS_UUID::Generate());
			break;
		case CAMERA:
			toReturn = new ComponentCamera(this, LS_UUID::Generate());
			break;
		case SCRIPT:
			toReturn = new ComponentScript(this, LS_UUID::Generate());
			break;
		case COLLIDERS:
			toReturn = new ComponentColliders(this, LS_UUID::Generate());
			break;
		case REFLECTION_PROBE:
			toReturn = new ComponentReflectionProbe(this, LS_UUID::Generate());
			break;
		case LIGHT:
			toReturn = new ComponentLight(this, LS_UUID::Generate());
			break;
		case RIGIDBODY:
			toReturn = new ComponentRigidbody(this, LS_UUID::Generate());
			break;
		case CHARACTER_CONTROLLER:
			toReturn = new ComponentCharacterController(this, LS_UUID::Generate());
			break;
		case JOINTS:
			toReturn = new ComponentJoints(this, LS_UUID::Generate());
			break;
		case AUDIO_SOURCE:
		case AUDIO_LISTENER:
		case MUSIC_PLAYER:
			toReturn = new ComponentAudio(this, type, LS_UUID::Generate());
			break;
		case TESTING:
			toReturn = new ComponentTexture(this, LS_UUID::Generate());
			break;
		default:
			if (UI::IsType(type))
				toReturn = new ComponentUI(this, type, LS_UUID::Generate());
			break;
	}

	if (toReturn != nullptr)
		components[type] = toReturn;

	return toReturn;
}

void GameObject::DeleteComponent(CO_TYPE type)
{
	if (components.empty())
		return;

	Component* component = components[type];

	if (component != nullptr)
	{
		RELEASE(component);
	}
	components.erase(type);
}

Component* GameObject::GetComponent(CO_TYPE type)
{
	std::map<CO_TYPE, Component*>::const_iterator found = components.find(type);
	return found == components.end() ? nullptr : found->second;
}

GameObject* GameObject::FindById(const std::string& id, bool activeOnly)
{
	if (activeOnly && !active)
		return nullptr;
	if (uuid == id)
		return this;
	for (GameObject* child : children)
	{
		if (GameObject* found = child->FindById(id, activeOnly))
			return found;
	}
	return nullptr;
}

void GameObject::AddChildren(GameObject* go)
{
	children.emplace_back(go);
	if (go->parent == nullptr)
		go->parent = this;
}

void GameObject::RemoveChildren(GameObject* go)
{
	if (children.empty())
		return;
	for (int i = 0; i < children.size(); ++i)
	{
		GameObject* aux = children[i];
		if (*children[i] == *go)
		{
			children.erase(children.begin() + i);
		}
	}
}

void GameObject::SetParent(GameObject* go)
{
	if (!go || go == this)
		return;
	if (parent != nullptr)
	{
		if (CheckParentsOfParent(go, this))
			return;
		Prefabs::Detach(this, go);
		parent->RemoveChildren(this);
	}
	parent = go;
	parent->children.emplace_back(this);
}

bool GameObject::CheckParentsOfParent(GameObject* go, GameObject* checkGO)
{
	if (go->parent == nullptr)
		return false;
	else
	{
		if (go->parent == checkGO)
			return true;
		else
			return CheckParentsOfParent(go->parent, checkGO);
	}
}

void GameObject::DeleteGameObject()
{
	parent->RemoveChildren(this);
	while (children.size() != 0)
	{
		if (children[0] != nullptr)
		{
			GameObject* go = children[0];
			go->DeleteGameObject();
			RELEASE(go);
		}
	}
	children.clear();
}

#pragma region Save/Load
nlohmann::ordered_json GameObject::Save()
{
	nlohmann::JsonData data;

	data.SetString("Name", this->name);
	if (!prefab.is_null())
		data.data["Prefab"] = prefab;
	if (!editorData.empty())
		data.data["Editor"] = editorData;
	if (!active)
		data.SetBool("Active", false);
	if (layer != 0)
		data.SetInt("Layer", layer);
	data.SetString("UUID", this->uuid);
	if (this->parent != nullptr)
		data.SetString("Parent_UUID", this->parent->uuid);
	else
	{
		data.data["Ambient"] = {ambient.x, ambient.y, ambient.z};
		if (!lighting.empty())
			data.data["Lighting"] = lighting;
		if (!postProcessing.empty())
			data.data["PostProcessing"] = postProcessing;
		if (lightProbes)
			data.data["LightProbes"] = lightProbes->Save();
	}

	std::vector<nlohmann::ordered_json> aux;
	for (const std::pair<const CO_TYPE, Component*>& component : components)
	{
		aux.push_back(component.second->Save());
	}
	data.data.emplace("Components", aux);

	return data.data;
}

void GameObject::Load(nlohmann::JsonData data)
{
	active = data.data.value("Active", true);
	layer = data.data.value("Layer", 0);
	lightProbes.reset();
	lighting = data.data.value("Lighting", "");
	postProcessing = data.data.value("PostProcessing", "");
	if (data.data.contains("LightProbes"))
		lightProbes = std::make_unique<LightProbeGrid>(data.data.at("LightProbes"));
	if (data.data.contains("Ambient"))
	{
		nlohmann::ordered_json& color = data.data.at("Ambient");
		ambient = float3(color.at(0), color.at(1), color.at(2));
	}
	if (data.data.contains("Prefab"))
		prefab = data.data.at("Prefab");
	if (data.data.contains("Editor") && data.data.at("Editor").is_object())
		editorData = data.data.at("Editor");
	this->name = data.GetString("Name");
	this->uuid = data.GetString("UUID");

	if (data.data.contains("Components"))
	{
		std::vector<nlohmann::ordered_json> aux;

		aux = data.data["Components"].get<nlohmann::ordered_json>();

		if (aux.size() > 0)
		{
			for (int i = 0; i < aux.size(); ++i)
			{
				nlohmann::JsonData componentData;
				componentData.data = aux.at(i);

				if (componentData.data.contains("Type"))
				{
					Component* theComponent = CreateComponent((CO_TYPE)componentData.GetInt("Type"));
					theComponent->Load(componentData);
				}
			}
		}
	}
}

#pragma endregion Save& Load

bool GameObject::HasChildren()
{
	return (children.size() != 0) ? true : false;
}

bool GameObject::operator==(const GameObject& other) const
{
	if (this == &other)
		return true; // This is the pointer for
	else
		return false;
}
