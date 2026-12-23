#include "RuntimeObjects.h"
#include "GameObject.h"
#include "ComponentScript.h"
#include "ComponentMaterial.h"
#include "ComponentCamera.h"
#include "ComponentMeshRenderer.h"
#include "Material.h"
#include "ShaderUniform.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "ModuleResources.h"
#include "LSUUID.h"
#include "PhysicsQueries.h"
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
			if (auto c = node->GetComponent<ComponentMaterial>(MATERIAL))
			{
				auto from = source ? source->GetComponent<ComponentMaterial>(MATERIAL) : nullptr;
				if (from && from->material) c->CopyRuntime(*from->material);
				else c->Isolate();
			}
			if (auto c = node->GetComponent<ComponentCamera>(CAMERA); c && source)
			{
				c->camera.frustum = source->GetComponent<ComponentCamera>(CAMERA)->camera.frustum;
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

		void Assign(ComponentMaterial& component, const std::string& id)
		{
			if (id.empty())
			{
				if (component.isolated) delete component.material;
				component.material = nullptr;
				component.missingMaterial.clear();
				return;
			}
			auto resource = ResourceProperties::Instance()->Find<ResourceMaterial>(id.c_str());
			if (!resource) throw std::runtime_error("Missing material asset.");
			ComponentMaterial loaded(component.owner, "");
			if (resource->GetMaterial()) resource->SetMaterialToComponent(&loaded);
			else resource->ImportFromProject(&loaded);
			if (!loaded.material) throw std::runtime_error("Failed to load material.");
			component.CopyRuntime(*loaded.material);
		}

		CO_TYPE GetKind(const std::string& name)
		{
			if (name == "Transform") return TRANSFORM;
			if (name == "MeshRenderer") return MESH_RENDERER;
			if (name == "Material") return MATERIAL;
			if (name == "Camera") return CAMERA;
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
			auto material = static_cast<ComponentMaterial*>(object->CreateComponent(MATERIAL));
			Assign(*material, PackageAsset(Primitives::material));
			PhysicsQueries::Primitive(object.get(), shape.name);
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
		if (op == "material" || op == "uniforms")
		{
			auto c = o.GetComponent<ComponentMaterial>(MATERIAL);
			if (!c) throw std::runtime_error("Material required.");
			if (op == "material")
			{
				if (!value.is_null()) Assign(*c, value.get<std::string>());
				return c->material ? c->material->uuid : "";
			}
			auto names = Json::array();
			if (c->material)
			{
				c->material->GetShader();
				for (auto u : c->material->uniforms)
				{
					names.push_back(u->name);
				}
			}
			return names;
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
		if ((type == CAMERA || type == MESH_RENDERER) && !o.GetComponent(TRANSFORM)) o.CreateComponent(TRANSFORM);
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
