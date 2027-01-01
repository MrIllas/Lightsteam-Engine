#include "ModuleUI.h"
#include "RuntimeObjects.h"
#include "GameObject.h"
#include "ComponentScript.h"
#include "ComponentCamera.h"
#include "ComponentColliders.h"
#include "ComponentMeshRenderer.h"
#include "ComponentParticleEmitter.h"
#include "ComponentRigidbody.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "ModuleResources.h"
#include "LSUUID.h"
#include "Prefabs.h"
#include "Primitives.h"
#include "SceneFormat.h"
#include <algorithm>

namespace RuntimeObjects
{
	namespace
	{
		void Prepare(GameObject* node, GameObject* source, Json& entries)
		{
			node->Init();
			ComponentMeshRenderer* from = source ? source->GetComponent<ComponentMeshRenderer>(MESH_RENDERER) : nullptr;
			if (from)
				node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->CopyMaterial(*from);
			ComponentParticleEmitter* emitter = source ? source->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER) : nullptr;
			if (emitter)
				node->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER)->materialSlot.CopyMaterial(emitter->materialSlot);
			if (ComponentCamera* c = node->GetComponent<ComponentCamera>(CAMERA); c && source)
			{
				c->camera.CopyView(source->GetComponent<ComponentCamera>(CAMERA)->camera);
			}
			if (ComponentRigidbody* body = node->GetComponent<ComponentRigidbody>(RIGIDBODY); body && source)
			{
				RigidbodyMotion& motion = source->GetComponent<ComponentRigidbody>(RIGIDBODY)->motion;
				body->motion.velocity = motion.velocity;
				body->motion.angularVelocity = motion.angularVelocity;
				body->motion.velocityChanged = true;
			}
			if (ComponentScript* scripts = node->GetComponent<ComponentScript>(SCRIPT))
			{
				for (ScriptEntry& entry : scripts->entries)
				{
					Json data = entry;
					data["object"] = node->uuid;
					entries.push_back(std::move(data));
				}
			}
			for (size_t i = 0; i < node->children.size(); ++i)
			{
				Prepare(node->children[i], source ? source->children.at(i) : nullptr, entries);
			}
		}

		std::string PackageAsset(const char* file)
		{
			std::string path = std::string(Primitives::folder) + "/" + file;
			for (std::pair<const std::string, Resource*>& idEntry : ResourceProperties::Instance()->resources)
			{
				const std::string& id = idEntry.first;
				Resource*& resource = idEntry.second;
				if (!resource || std::filesystem::path(resource->GetAssetsFile()) != path)
					continue;
				if (ResourceModel* model = dynamic_cast<ResourceModel*>(resource); model && model->meshes.size() == 1)
				{
					return model->meshes.front()->GetUUID();
				}
				if (resource->GetType() == RESOURCE_TYPE::MESH || resource->GetType() == RESOURCE_TYPE::MATERIAL)
					return id;
			}
			throw std::runtime_error("Missing primitive resource: " + path);
		}

		CO_TYPE GetKind(const std::string& name)
		{
			if (name == "Transform")
				return TRANSFORM;
			if (name == "MeshRenderer")
				return MESH_RENDERER;
			if (name == "Light")
				return LIGHT;
			if (name == "AudioListener")
				return AUDIO_LISTENER;
			if (name == "MusicPlayer")
				return MUSIC_PLAYER;
			if (name == "Animator")
				return ANIMATOR;
			if (name == "Director")
				return DIRECTOR;
			if (name == "ParticleEmitter")
				return PARTICLE_EMITTER;
			if (name == "Camera")
				return CAMERA;
			if (name == "Rigidbody")
				return RIGIDBODY;
			if (name == "CharacterController")
				return CHARACTER_CONTROLLER;
			if (CO_TYPE kind = UI::Type(name); kind != NONE)
				return kind;
			throw std::runtime_error("Unknown component: " + name);
		}
	}

	std::unique_ptr<GameObject> Spawn(GameObject* source, const std::string& prefab, const Json& values, Json& entries)
	{
		nlohmann::ordered_json rows = source ? Scripts::Snapshot(source) : Prefabs::Load(prefab);
		rows.at(0).erase("Parent_UUID");
		Prefabs::StripLinks(rows);
		for (nlohmann::ordered_json& row : rows)
		{
			for (nlohmann::ordered_json& c : row.at("Components"))
			{
				if (c.at("Type") == CAMERA)
					c["Main_camera"] = false;
				if (c.at("Type") == SCRIPT)
				{
					for (nlohmann::ordered_json& e : c.at("Entries"))
					{
						std::string id = e.at("instanceId").get<std::string>();
						if (values.contains(id))
							e.update(values.at(id));
					}
				}
			}
		}
		SceneFormat::Validate({{"GameObjects", rows}}, false);
		std::unique_ptr<GameObject> object = SceneFormat::Instantiate(rows, true);
		Prepare(object.get(), source, entries);
		return object;
	}

	std::unique_ptr<GameObject> Primitive(const std::string& name)
	{
		for (const Primitives::Shape& shape : Primitives::shapes)
		{
			std::string key = shape.name;
			std::erase(key, ' ');
			if (key != name)
				continue;
			std::unique_ptr<GameObject> object = std::make_unique<GameObject>(shape.name);
			std::string mesh = PackageAsset(shape.file);
			ComponentMeshRenderer* renderer = static_cast<ComponentMeshRenderer*>(object->CreateComponent(MESH_RENDERER));
			renderer->AssignMesh(mesh);
			renderer->AssignMaterial(PackageAsset(Primitives::material));
			ComponentColliders::AddPrimitive(object.get(), shape.name);
			object->Init();
			return object;
		}
		throw std::runtime_error("Unknown primitive: " + name);
	}

	Json ParseComponent(GameObject& o, const std::string& op, const std::string& key, const Json& value)
	{
		if (op == "attach")
		{
			ComponentScript* scripts = o.GetComponent<ComponentScript>(SCRIPT);
			if (!scripts)
				scripts = static_cast<ComponentScript*>(o.CreateComponent(SCRIPT));
			scripts->entries.push_back({LS_UUID::Generate(), value.get<std::string>(), key});
			return scripts->entries.back().instanceId;
		}
		if (op == "detach")
		{
			if (ComponentScript* scripts = o.GetComponent<ComponentScript>(SCRIPT))
			{
				std::erase_if(scripts->entries, [&](ScriptEntry& e)
				{
					return e.instanceId == key;
				});
			}
			return true;
		}
		if (op == "mesh")
		{
			ComponentMeshRenderer* renderer = o.GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
			if (!renderer)
				throw std::runtime_error("MeshRenderer required.");
			if (!value.is_null())
			{
				std::string id = value.get<std::string>();
				if (!id.empty() && !ResourceProperties::Instance()->Find<ResourceMesh>(id.c_str()))
				{
					throw std::runtime_error("Missing mesh.");
				}
				renderer->AssignMesh(id);
			}
			return renderer->Resource() ? renderer->Resource()->GetUUID() : "";
		}
		CO_TYPE type = GetKind(key);
		Component* current = o.GetComponent(type);
		if (op == "componentId")
			return current ? current->uuid : "";
		if (op == "enabled")
		{
			if (!current)
				throw std::runtime_error("Missing component " + key);
			if (!value.is_null())
				current->active = value;
			return current->active;
		}
		if (op == "removeComponent")
		{
			if (type == TRANSFORM || !current || value != current->uuid)
				throw std::runtime_error("Invalid component removal.");
			o.DeleteComponent(type);
			return true;
		}
		if (current)
			throw std::runtime_error("Duplicate component: " + key);
		if (UI::IsType(type))
			return UI::Attach(&o, type)->uuid;
		if (type != TRANSFORM && !o.GetComponent(TRANSFORM))
			o.CreateComponent(TRANSFORM);
		Component* added = o.CreateComponent(type);
		if (!added)
			throw std::runtime_error("Cannot attach " + key);
		added->Init();
		return added->uuid;
	}

	Json Resources(const std::string& op, const std::string& id)
	{
		std::map<std::string, Resource*>& pool = ResourceProperties::Instance()->resources;
		if (op == "resourceName")
		{
			if (!pool.contains(id) || !pool.at(id))
				throw std::runtime_error("Missing resource.");
			return pool.at(id)->GetName();
		}
		nlohmann::ordered_json ids = Json::array();
		for (std::pair<const std::string, Resource*>& keyEntry : pool)
		{
			const std::string& key = keyEntry.first;
			Resource*& asset = keyEntry.second;
			if (asset && !IsEditorDocument(asset->GetType()))
				ids.push_back(Json::array({key, int(asset->GetType())}));
		}
		return ids;
	}
}
