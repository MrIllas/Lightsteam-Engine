#include "PhysicsCommands.h"
#include "Tools/NlohmannUtilities.h"
#include "ComponentCharacterController.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentRigidbody.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "MeshQueries.h"
#include "Physics.h"
#include "PlayerAPI.h"
#include "MeshRenderer.h"

#include <algorithm>
#include <stdexcept>

namespace
{
	using Json = nlohmann::ordered_json;

	constexpr const char* characterShape = "CharacterController";

	Json DescribeBounds(GameObject* object, const AABB& box)
	{
		ComponentTransform* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
		if (!transform)
			throw std::runtime_error("Transform required");
		const AABB bounds = MeshQueries::WorldBounds(box, transform->GetWorldMatrix().Transposed());
		return {{"Center", SettingValues::FromVector(bounds.CenterPoint())}, {"Size", SettingValues::FromVector(bounds.Size())}};
	}

	AABB MeshBox(GameObject* object)
	{
		AABB box;
		if (const Meshe* mesh = ComponentColliders::MeshOf(object))
			box = mesh->localAABB;
		else
			box.SetFromCenterAndSize(float3::zero, float3::zero);
		return box;
	}

	AABB LocalBox(GameObject* object, const ColliderSettings& collider)
	{
		if (collider.shape == "MeshCollider")
			return MeshBox(object);
		float3 size = collider.size;
		if (collider.shape != "BoxCollider")
		{
			size = float3::one * (collider.radius * 2);
			if (collider.shape == "CapsuleCollider")
				size[collider.direction] = std::max(collider.height, collider.radius * 2);
		}
		AABB box;
		box.SetFromCenterAndSize(collider.center, size);
		return box;
	}

	// The capsule of a character counts as a collider with the component's own ID.
	ColliderSettings Capsule(const ComponentCharacterController& character)
	{
		ColliderSettings capsule;
		capsule.instanceId = character.uuid;
		capsule.shape = "CapsuleCollider";
		capsule.center = character.settings.center;
		capsule.radius = character.settings.radius;
		capsule.height = character.settings.height;
		return capsule;
	}

	Json Name(GameObject* object, const std::string& shape, const std::string& id)
	{
		return {{"owner", object->uuid}, {"shape", shape}, {"instanceId", id}};
	}

	template<class Group, class Fn> void ForEntries(GameObject* object, CO_TYPE type, const Fn& fn)
	{
		if (Group* group = object->GetComponent<Group>(type))
		{
			for (typename Group::Entries::value_type& entry : group->entries)
			{
				fn(entry);
			}
		}
	}

	Json ListColliders(GameObject* object)
	{
		nlohmann::ordered_json list = Json::array();
		ForEntries<ComponentColliders>(object, COLLIDERS, [&](ColliderSettings& entry)
		{
			list.push_back(Name(object, entry.shape, entry.instanceId));
		});
		if (Component* character = object->GetComponent(CHARACTER_CONTROLLER))
			list.push_back(Name(object, characterShape, character->uuid));
		return list;
	}

	Json ListJoints(GameObject* object)
	{
		nlohmann::ordered_json list = Json::array();
		ForEntries<ComponentJoints>(object, JOINTS, [&](JointSettings& entry)
		{
			list.push_back(Name(object, entry.shape, entry.instanceId));
		});
		return list;
	}

	Json Find(GameObject* object, const std::string& id, Json (*list)(GameObject*))
	{
		for (nlohmann::ordered_json& entry : list(object))
		{
			if (entry.at("instanceId") == id)
				return entry;
		}
		for (GameObject* child : object->children)
		{
			nlohmann::ordered_json result = Find(child, id, list);
			if (!result.is_null())
				return result;
		}
		return nullptr;
	}

	// Reads, changes or removes one collider or joint. Returns null when it no longer exists.
	template<class Group, class Describe, class Update>
	Json ProcessEntry(GameObject* object, CO_TYPE type, const std::string& id, const Json& value, bool enabledOnly, const Describe& describe,
		const Update& update)
	{
		Group* group = object->GetComponent<Group>(type);
		if (!group)
			return nullptr;
		typename Group::Entries::iterator entry = std::ranges::find_if(group->entries, [&](const typename Group::Entries::value_type& item)
		{
			return item.instanceId == id;
		});
		if (entry == group->entries.end())
			return nullptr;
		if (enabledOnly)
			return entry->enabled;
		if (value.is_null())
			return describe(*entry);
		if (value == "remove")
		{
			group->entries.erase(entry);
			if (group->entries.empty())
				object->DeleteComponent(type);
			return true;
		}
		if (value.contains("instanceId") || value.contains("shape"))
			throw std::runtime_error("Cannot change what a component is.");
		update(*entry);
		return true;
	}

	Json ProcessCollider(GameObject* object, const std::string& id, const Json& value, bool enabledOnly)
	{
		if (ComponentCharacterController* character = object->GetComponent<ComponentCharacterController>(CHARACTER_CONTROLLER);
			character && character->uuid == id)
		{
			if (enabledOnly)
				return character->active;
			if (value.is_null())
			{
				const ColliderSettings capsule = Capsule(*character);
				nlohmann::ordered_json result = capsule.Describe();
				result.update(character->settings.Save());
				result["enabled"] = character->active;
				result["bounds"] = DescribeBounds(object, LocalBox(object, capsule));
				return result;
			}
			if (value == "remove")
			{
				object->DeleteComponent(CHARACTER_CONTROLLER);
				return true;
			}
			CharacterSettings next = character->settings;
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : value.items())
			{
				const std::string& name = nameEntry.key();
				const nlohmann::ordered_json& setting = nameEntry.value();
				if (name != "enabled")
					next.Set(name, setting);
			}
			if (value.contains("enabled"))
				character->active = SettingValues::ToToggle("enabled", value.at("enabled"));
			character->settings = next;
			return true;
		}
		auto describe = [&](const ColliderSettings& collider)
		{
			nlohmann::ordered_json result = collider.Describe();
			result["bounds"] = DescribeBounds(object, LocalBox(object, collider));
			return result;
		};
		auto update = [&](ColliderSettings& collider)
		{
			collider.Update(value);
		};
		return ProcessEntry<ComponentColliders>(object, COLLIDERS, id, value, enabledOnly, describe, update);
	}

	Json ProcessJoint(GameObject* object, const std::string& id, const Json& value, bool enabledOnly)
	{
		auto describe = [](const JointSettings& joint)
		{
			return joint.Save();
		};
		auto update = [&](JointSettings& joint)
		{
			joint.Update(value);
		};
		return ProcessEntry<ComponentJoints>(object, JOINTS, id, value, enabledOnly, describe, update);
	}

	Json ProcessLayer(GameObject* object, const Json& value)
	{
		if (!value.is_null())
		{
			const int layer = value;
			if (layer < 0 || layer > 31)
				throw std::runtime_error("Layer index must be 0 to 31");
			object->layer = layer;
		}
		return object->layer;
	}

	Json ProcessRigidbody(GameObject* object, const std::string& key, const Json& value)
	{
		ComponentRigidbody* body = object->GetComponent<ComponentRigidbody>(RIGIDBODY);
		if (!body)
			throw std::runtime_error("Rigidbody required");
		if (!value.is_null())
			body->settings.Set(key, value);
		return body->settings.Save().at(key);
	}

	Json ProcessGravity(const Json& value)
	{
		if (!value.is_null())
			Physics::SetGravity(SettingValues::ToVector("gravity", value));
		return SettingValues::FromVector(Physics::GetSettings().gravity);
	}

	Json ProcessIgnoredLayers(const Json& value)
	{
		const int first = value.at(0), second = value.at(1);
		if (first < 0 || first > 31 || second < 0 || second > 31)
			throw std::runtime_error("Layer index must be 0 to 31");
		if (value.size() > 2)
			Physics::IgnoreLayers(first, second, value.at(2));
		return (Physics::GetSettings().ignored[first] & (1u << second)) != 0;
	}

	constexpr const char* sceneOps[] = {"layers", "findCollider", "findJoint", "gravity", "ignoreLayers"};
	constexpr const char* objectOps[] = {
		"layer", "colliderEnabled", "collider", "colliders", "meshBounds", "jointEnabled", "joint", "joints", "rigidbody"};
}

bool PhysicsCommands::Handles(const std::string& op)
{
	return std::ranges::find(sceneOps, op) != std::end(sceneOps) || std::ranges::find(objectOps, op) != std::end(objectOps);
}

bool PhysicsCommands::Changes(const std::string& op)
{
	return std::ranges::find(objectOps, op) != std::end(objectOps);
}

bool PhysicsCommands::Process(const Json& request, Json& result, GameObject* root, GameObject* owner)
{
	const std::string op = request.at("op").get<std::string>(), key = request.at("key").get<std::string>();
	const nlohmann::ordered_json& value = request.at("value");
	if (op == "layers")
		result = PlayerAPI::GetSettings().layers;
	else if (op == "findCollider")
		result = Find(root, key, ListColliders);
	else if (op == "findJoint")
		result = Find(root, key, ListJoints);
	else if (op == "gravity")
		result = ProcessGravity(value);
	else if (op == "ignoreLayers")
		result = ProcessIgnoredLayers(value);
	else if (!owner)
		return false;
	else if (op == "meshBounds")
		result = DescribeBounds(owner, MeshBox(owner));
	else if (op == "layer")
		result = ProcessLayer(owner, value);
	else if (op == "rigidbody")
		result = ProcessRigidbody(owner, key, value);
	else if (op == "colliders")
	{
		if (value.is_null())
			result = ListColliders(owner);
		else
		{
			ColliderSettings& added = ComponentColliders::Add(owner, value);
			result = Name(owner, added.shape, added.instanceId);
		}
	}
	else if (op == "joints")
	{
		if (value.is_null())
			result = ListJoints(owner);
		else
		{
			JointSettings& added = ComponentJoints::Add(owner, value);
			result = Name(owner, added.shape, added.instanceId);
		}
	}
	else if (op == "collider" || op == "colliderEnabled")
	{
		result = ProcessCollider(owner, key, value, op == "colliderEnabled");
		if (result.is_null() && !value.is_null())
			throw std::runtime_error("Collider no longer exists");
	}
	else if (op == "joint" || op == "jointEnabled")
	{
		result = ProcessJoint(owner, key, value, op == "jointEnabled");
		if (result.is_null() && !value.is_null())
			throw std::runtime_error("Joint no longer exists");
	}
	else
		return false;
	return true;
}
