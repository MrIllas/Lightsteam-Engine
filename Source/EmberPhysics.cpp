#include "EmberPhysics.h"
#include "Tools/NlohmannUtilities.h"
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
		for (const NlohmannUtilities::Item<const nlohmann::json>& nameEntry : args.items())
		{
			const std::string& name = nameEntry.key();
			const nlohmann::json& value = nameEntry.value();
			if (std::ranges::find(addresses, name) != std::end(addresses))
				continue;
			if (value.is_array() && value.size() == 3)
				settings[name] = {{"X", value[0]}, {"Y", value[1]}, {"Z", value[2]}};
			else
				settings[name] = value;
		}
		return settings;
	}

	Json WriteSettings(const Json& settings)
	{
		Json result = settings;
		for (nlohmann::json& value : result)
		{
			if (value.is_object() && value.contains("X"))
				value = Json::array({value.at("X"), value.at("Y"), value.at("Z")});
		}
		return result;
	}

	// The one entry that the arguments describe.
	template<class Group> typename Group::Entries::iterator FindEntry(GameObject* object, CO_TYPE type, const Json& args)
	{
		const std::string shape = args.at("component").get<std::string>();
		const std::string instance = args.value("instance", "");
		Group* group = object->GetComponent<Group>(type);
		if (!group)
			throw Ember::EditorIssue("Missing component.");
		const auto matches = [&](const typename Group::Entries::value_type& entry)
		{
			return entry.shape == shape && (instance.empty() || entry.instanceId == instance);
		};
		const std::ptrdiff_t count = std::ranges::count_if(group->entries, matches);
		if (!count)
			throw Ember::EditorIssue("Missing component.");
		if (count > 1)
			throw Ember::EditorIssue("This node has several of these components. Add the instance from inspect.");
		return std::ranges::find_if(group->entries, matches);
	}

	// Rigidbodies and characters check one setting at a time.
	template<class Component> Json EditComponent(GameObject* object, CO_TYPE type, const Json& settings)
	{
		Component* component = object->GetComponent<Component>(type);
		if (!component)
			throw Ember::EditorIssue("Missing component.");
		decltype(Component::settings) next = component->settings;
		for (const NlohmannUtilities::Item<const nlohmann::json>& nameEntry : settings.items())
		{
			const std::string& name = nameEntry.key();
			const nlohmann::json& value = nameEntry.value();
			next.Set(name, value);
		}
		component->settings = next;
		return next.Save();
	}

	Json EditJoint(GameObject* object, const Json& args, Json settings)
	{
		std::vector<JointSettings>::iterator joint = FindEntry<ComponentJoints>(object, JOINTS, args);
		if (settings.contains("connected"))
		{
			nlohmann::json& connected = settings["connected"];
			GameObject* root = object;
			while (root->parent)
			{
				root = root->parent;
			}
			if (connected == "world")
				connected = "";
			else if (connected == object->uuid || connected == root->uuid || !Scripts::Find(root, connected.get<std::string>()))
			{
				throw Ember::EditorIssue("Connect a joint to another node's ID, or to world.");
			}
		}
		joint->Update(settings);
		Json result = joint->Save();
		if (joint->connected.empty())
			result["connected"] = "world";
		return result;
	}

	template<class Group> void RemoveEntry(GameObject* object, CO_TYPE type, const Json& args)
	{
		typename Group::Entries::iterator entry = FindEntry<Group>(object, type, args);
		Group* group = object->GetComponent<Group>(type);
		group->entries.erase(entry);
		if (group->entries.empty())
			object->DeleteComponent(type);
	}
}

CO_TYPE EmberPhysics::FindType(const std::string& component)
{
	if (component == "rigidbody")
		return RIGIDBODY;
	if (component == "character")
		return CHARACTER_CONTROLLER;
	if (ComponentColliders::IsShape(component))
		return COLLIDERS;
	if (ComponentJoints::IsShape(component))
		return JOINTS;
	return NONE;
}

Json EmberPhysics::Add(GameObject* object, const std::string& component)
{
	const CO_TYPE type = FindType(component);
	Json address = {{"component", component}};
	if (type == COLLIDERS)
		address["instance"] = ComponentColliders::Add(object, component).instanceId;
	else if (type == JOINTS)
		address["instance"] = ComponentJoints::Add(object, component).instanceId;
	else
	{
		if (object->GetComponent(type))
			throw Ember::EditorIssue("This component already exists.");
		if (!object->GetComponent(TRANSFORM))
			object->CreateComponent(TRANSFORM);
		object->CreateComponent(type);
	}
	return Edit(object, address);
}

Json EmberPhysics::Edit(GameObject* object, const Json& args)
{
	const CO_TYPE type = FindType(args.at("component").get<std::string>());
	const nlohmann::json settings = ReadSettings(args);
	try
	{
		switch (type)
		{
			case RIGIDBODY:
				return WriteSettings(EditComponent<ComponentRigidbody>(object, type, settings));
			case CHARACTER_CONTROLLER:
				return WriteSettings(EditComponent<ComponentCharacterController>(object, type, settings));
			case JOINTS:
				return WriteSettings(EditJoint(object, args, settings));
			case COLLIDERS:
			{
				std::vector<ColliderSettings>::iterator collider = FindEntry<ComponentColliders>(object, type, args);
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
	const CO_TYPE type = FindType(args.at("component").get<std::string>());
	if (type == COLLIDERS)
		RemoveEntry<ComponentColliders>(object, type, args);
	else if (type == JOINTS)
		RemoveEntry<ComponentJoints>(object, type, args);
	else
	{
		if (!object->GetComponent(type))
			throw Ember::EditorIssue("Missing component.");
		if (type == RIGIDBODY && object->GetComponent(JOINTS))
			throw Ember::EditorIssue("Remove the joints first. They need this rigidbody.");
		object->DeleteComponent(type);
	}
}
