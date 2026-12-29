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
			auto from = source ? source->GetComponent<ComponentMeshRenderer>(MESH_RENDERER) : nullptr;
			if (from) node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER)->CopyMaterial(*from);
			auto* emitter = source ? source->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER) : nullptr;
			if (emitter) node->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER)->materialSlot.CopyMaterial(emitter->materialSlot);
			if (auto c = node->GetComponent<ComponentCamera>(CAMERA); c && source)
			{
				c->camera.CopyView(source->GetComponent<ComponentCamera>(CAMERA)->camera);
			}
			if (auto body = node->GetComponent<ComponentRigidbody>(RIGIDBODY); body && source)
			{
				auto& motion = source->GetComponent<ComponentRigidbody>(RIGIDBODY)->motion;
				body->motion.velocity = motion.velocity;
				body->motion.angularVelocity = motion.angularVelocity;
				body->motion.velocityChanged = true;
			}
			if (auto scripts = node->GetComponent<ComponentScript>(SCRIPT))
			{
				for (auto& entry : scripts->entries)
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
			auto path = std::string(Primitives::folder) + "/" + file;
			for (auto& [id, resource] : ResourceProperties::Instance()->resources)
			{
				if (!resource || std::filesystem::path(resource->GetAssetsFile()) != path) continue;
				if (auto model = dynamic_cast<ResourceModel*>(resource); model && model->meshes.size() == 1)
				{
					return model->meshes.front()->GetUUID();
				}
				if (resource->GetType() == RESOURCE_TYPE::MESH || resource->GetType() == RESOURCE_TYPE::MATERIAL) return id;
			}
			throw std::runtime_error("Missing primitive resource: " + path);
		}

		CO_TYPE GetKind(const std::string& name)
		{
			if (name == "Transform") return TRANSFORM;
			if (name == "MeshRenderer") return MESH_RENDERER;
			if (name == "Light") return LIGHT;
			if (name == "AudioListener") return AUDIO_LISTENER;
			if (name == "MusicPlayer") return MUSIC_PLAYER;
			if (name == "Animator") return ANIMATOR;
			if (name == "Director") return DIRECTOR;
			if (name == "ParticleEmitter") return PARTICLE_EMITTER;
			if (name == "Camera") return CAMERA;
			if (name == "Rigidbody") return RIGIDBODY;
			if (name == "CharacterController") return CHARACTER_CONTROLLER;
			if (auto kind = UI::Type(name); kind != NONE)
				return kind;
			throw std::runtime_error("Unknown component: " + name);
		}
	}

	std::unique_ptr<GameObject> Spawn(GameObject* source, const std::string& prefab, const Json& values, Json& entries)
	{
		auto rows = source ? Scripts::Snapshot(source) : Prefabs::Load(prefab);
		rows.at(0).erase("Parent_UUID");
		Prefabs::StripLinks(rows);
		for (auto& row : rows)
		{
			for (auto& c : row.at("Components"))
			{
				if (c.at("Type") == CAMERA) c["Main_camera"] = false;
				if (c.at("Type") == SCRIPT)
				{
					for (auto& e : c.at("Entries"))
					{
						auto id = e.at("instanceId").get<std::string>();
						if (values.contains(id)) e.update(values.at(id));
					}
				}
			}
		}
		SceneFormat::Validate({{"GameObjects", rows}}, false);
		auto object = SceneFormat::Instantiate(rows, true);
		Prepare(object.get(), source, entries);
		return object;
	}

	std::unique_ptr<GameObject> Primitive(const std::string& name)
	{
		for (auto& shape : Primitives::shapes)
		{
			std::string key = shape.name;
			std::erase(key, ' ');
			if (key != name) continue;
			auto object = std::make_unique<GameObject>(shape.name);
			auto mesh = PackageAsset(shape.file);
			auto renderer = static_cast<ComponentMeshRenderer*>(object->CreateComponent(MESH_RENDERER));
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
			auto scripts = o.GetComponent<ComponentScript>(SCRIPT);
			if (!scripts) scripts = static_cast<ComponentScript*>(o.CreateComponent(SCRIPT));
			scripts->entries.push_back({LS_UUID::Generate(), value.get<std::string>(), key});
			return scripts->entries.back().instanceId;
		}
		if (op == "detach")
		{
			if (auto scripts = o.GetComponent<ComponentScript>(SCRIPT))
			{
				std::erase_if(scripts->entries, [&](auto& e) { return e.instanceId == key; });
			}
			return true;
		}
		if (op == "mesh")
		{
			auto renderer = o.GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
			if (!renderer) throw std::runtime_error("MeshRenderer required.");
			if (!value.is_null())
			{
				auto id = value.get<std::string>();
				if (!id.empty() && !ResourceProperties::Instance()->Find<ResourceMesh>(id.c_str()))
				{
					throw std::runtime_error("Missing mesh.");
				}
				renderer->AssignMesh(id);
			}
			return renderer->Resource() ? renderer->Resource()->GetUUID() : "";
		}
		auto type = GetKind(key);
		auto current = o.GetComponent(type);
		if (op == "componentId") return current ? current->uuid : "";
		if (op == "enabled")
		{
			if (!current) throw std::runtime_error("Missing component " + key);
			if (!value.is_null()) current->active = value;
			return current->active;
		}
		if (op == "removeComponent")
		{
			if (type == TRANSFORM || !current || value != current->uuid) throw std::runtime_error("Invalid component removal.");
			o.DeleteComponent(type);
			return true;
		}
		if (current) throw std::runtime_error("Duplicate component: " + key);
		if (UI::IsType(type))
			return UI::Attach(&o, type)->uuid;
		if (type != TRANSFORM && !o.GetComponent(TRANSFORM)) o.CreateComponent(TRANSFORM);
		auto added = o.CreateComponent(type);
		if (!added) throw std::runtime_error("Cannot attach " + key);
		added->Init();
		return added->uuid;
	}

	Json Resources(const std::string& op, const std::string& id)
	{
		auto& pool = ResourceProperties::Instance()->resources;
		if (op == "resourceName")
		{
			if (!pool.contains(id) || !pool.at(id)) throw std::runtime_error("Missing resource.");
			return pool.at(id)->GetName();
		}
		auto ids = Json::array();
		for (auto& [key, asset] : pool)
		{
			if (asset && !IsEditorDocument(asset->GetType())) ids.push_back(Json::array({key, int(asset->GetType())}));
		}
		return ids;
	}
}
