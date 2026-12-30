#include "EmberPhysics.h"
#include "ComponentCharacterController.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentRigidbody.h"
#include "EmberActions.h"
#include "GameObject.h"
#include "ScriptRuntime.h"

#include <algorithm>

namespace
{
	using Json = EmberPhysics::Json;
	constexpr const char* addresses[] = {"node", "component", "instance"};

	// Ember writes vectors as arrays, as in every other action.
	Json ReadSettings(const Json& args)
	{
		Json settings = Json::object();
		for (auto& [name, value] : args.items())
		{
			if (std::ranges::find(addresses, name) != std::end(addresses)) continue;
			if (value.is_array() && value.size() == 3) settings[name] = {{"X", value[0]}, {"Y", value[1]}, {"Z", value[2]}};
			else settings[name] = value;
		}
		return settings;
	}

	Json WriteSettings(const Json& settings)
	{
		Json result = settings;
		for (auto& value : result)
		{
			if (value.is_object() && value.contains("X")) value = Json::array({value.at("X"), value.at("Y"), value.at("Z")});
		}
		return result;
	}

	// The one entry that the arguments describe.
	template<class Group>
	auto FindEntry(GameObject* object, CO_TYPE type, const Json& args)
	{
		const auto shape = args.at("component").get<std::string>();
		const auto instance = args.value("instance", "");
		auto* group = object->GetComponent<Group>(type);
		if (!group) throw Ember::EditorIssue("Missing component.");
		auto matches = [&](auto& entry) { return entry.shape == shape && (instance.empty() || entry.instanceId == instance); };
		const auto count = std::ranges::count_if(group->entries, matches);
		if (!count) throw Ember::EditorIssue("Missing component.");
		if (count > 1) throw Ember::EditorIssue("This node has several of these components. Add the instance from inspect.");
		return std::ranges::find_if(group->entries, matches);
	}

	// Rigidbodies and characters check one setting at a time.
	template<class Component>
	Json EditComponent(GameObject* object, CO_TYPE type, const Json& settings)
	{
		auto* component = object->GetComponent<Component>(type);
		if (!component) throw Ember::EditorIssue("Missing component.");
		auto next = component->settings;
		for (auto& [name, value] : settings.items())
		{
			next.Set(name, value);
		}
		component->settings = next;
		return next.Save();
	}

	Json EditJoint(GameObject* object, const Json& args, Json settings)
	{
		auto joint = FindEntry<ComponentJoints>(object, JOINTS, args);
		if (settings.contains("connected"))
		{
			auto& connected = settings["connected"];
			auto* root = object;
			while (root->parent)
			{
				root = root->parent;
			}
			if (connected == "world") connected = "";
			else if (connected == object->uuid || connected == root->uuid || !Scripts::Find(root, connected.get<std::string>()))
			{
				throw Ember::EditorIssue("Connect a joint to another node's ID, or to world.");
			}
		}
		joint->Update(settings);
		Json result = joint->Save();
		if (joint->connected.empty()) result["connected"] = "world";
		return result;
	}

	template<class Group>
	void RemoveEntry(GameObject* object, CO_TYPE type, const Json& args)
	{
		auto entry = FindEntry<Group>(object, type, args);
		auto* group = object->GetComponent<Group>(type);
		group->entries.erase(entry);
		if (group->entries.empty()) object->DeleteComponent(type);
	}
}

CO_TYPE EmberPhysics::FindType(const std::string& component)
{
	if (component == "rigidbody") return RIGIDBODY;
	if (component == "character") return CHARACTER_CONTROLLER;
	if (ComponentColliders::IsShape(component)) return COLLIDERS;
	if (ComponentJoints::IsShape(component)) return JOINTS;
	return NONE;
}

Json EmberPhysics::Add(GameObject* object, const std::string& component)
{
	const auto type = FindType(component);
	Json address = {{"component", component}};
	if (type == COLLIDERS) address["instance"] = ComponentColliders::Add(object, component).instanceId;
	else if (type == JOINTS) address["instance"] = ComponentJoints::Add(object, component).instanceId;
	else
	{
		if (object->GetComponent(type)) throw Ember::EditorIssue("This component already exists.");
		if (!object->GetComponent(TRANSFORM)) object->CreateComponent(TRANSFORM);
		object->CreateComponent(type);
	}
	return Edit(object, address);
}

Json EmberPhysics::Edit(GameObject* object, const Json& args)
{
	const auto type = FindType(args.at("component").get<std::string>());
	const auto settings = ReadSettings(args);
	try
	{
		switch (type)
		{
			case RIGIDBODY: return WriteSettings(EditComponent<ComponentRigidbody>(object, type, settings));
			case CHARACTER_CONTROLLER: return WriteSettings(EditComponent<ComponentCharacterController>(object, type, settings));
			case JOINTS: return WriteSettings(EditJoint(object, args, settings));
			case COLLIDERS:
			{
				auto collider = FindEntry<ComponentColliders>(object, type, args);
				collider->Update(settings);
				return WriteSettings(collider->Describe());
			}
		}
	}
	catch (const Ember::EditorIssue&)
	{
		throw;
	}
	catch (const std::exception& error)
	{
		// The settings explain what is wrong, so Ember can correct the value.
		throw Ember::EditorIssue(error.what());
	}
	throw Ember::EditorIssue("Expected rigidbody, character, a collider type or a joint type.");
}

void EmberPhysics::Remove(GameObject* object, const Json& args)
{
	const auto type = FindType(args.at("component").get<std::string>());
	if (type == COLLIDERS) RemoveEntry<ComponentColliders>(object, type, args);
	else if (type == JOINTS) RemoveEntry<ComponentJoints>(object, type, args);
	else
	{
		if (!object->GetComponent(type)) throw Ember::EditorIssue("Missing component.");
		if (type == RIGIDBODY && object->GetComponent(JOINTS)) throw Ember::EditorIssue("Remove the joints first. They need this rigidbody.");
		object->DeleteComponent(type);
	}
}
