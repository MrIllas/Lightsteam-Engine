#include "AudioTypes.h"
#include "Tools/NlohmannUtilities.h"
#include "InspectorPlay.h"
#include "Authoring.h"
#include "ProjectHistory.h"
#include "GameObject.h"
#include "ComponentScript.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentMeshRenderer.h"
#include "ComponentParticleEmitter.h"
#include "Material.h"
#include "MaterialEditor.h"
#include "ModuleResources.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include <algorithm>
#include <set>

namespace
{
	using Json = Scripts::Json;

	void Index(GameObject* node, std::map<std::string, GameObject*>& objects)
	{
		objects[node->uuid] = node;
		for (GameObject* child : node->children)
			Index(child, objects);
	}

	void Warning(const std::string& message)
	{
		LOG(LOG_TYPE::ATTENTION, "Keep on Stop: %s", message.c_str());
	}

	void Append(std::string& text, const std::string& detail)
	{
		if (!text.empty())
			text += ", ";
		text += detail;
	}

	Json NodeValues(const GameObject& node)
	{
		Json values = {{"name", node.name}, {"active", node.active}, {"layer", node.layer}};
		if (!node.parent)
			values["ambient"] = SettingValues::FromVector(node.ambient);
		return values;
	}

	// Entries are independent targets, even when several share one shape or class.
	std::vector<std::string> Entries(Component& component)
	{
		std::vector<std::string> result;
		auto collect = [&]<class Entries>(const Entries& entries)
		{
			for (const typename Entries::value_type& entry : entries)
				result.push_back(entry.instanceId);
		};
		switch (component.type)
		{
			case SCRIPT:
				collect(static_cast<ComponentScript&>(component).entries);
				break;
			case AUDIO_SOURCE:
				for (nlohmann::ordered_json& item : static_cast<ComponentAudio&>(component).settings)
					result.push_back(item.at("instanceId"));
				break;
			case COLLIDERS:
				collect(static_cast<ComponentColliders&>(component).entries);
				break;
			case JOINTS:
				collect(static_cast<ComponentJoints&>(component).entries);
				break;
			default:
				break;
		}
		return result;
	}

	std::string Label(GameObject& object, const std::string& key)
	{
		if (key == object.uuid)
			return "Node properties";
		for (std::pair<const CO_TYPE, Component*>& typeEntry : object.components)
		{
			const CO_TYPE& type = typeEntry.first;
			Component*& component = typeEntry.second;
			std::string label = ComponentTypeToString(type);
			const std::vector<std::string> entries = Entries(*component);
			if (key == component->uuid)
				return entries.empty() ? label : label + " enabled";
			std::vector<std::string>::const_iterator found = std::ranges::find(entries, key);
			if (found == entries.end())
				continue;
			const std::ptrdiff_t index = found - entries.begin();
			if (type == SCRIPT)
				label = static_cast<ComponentScript*>(component)->entries.at(index).className;
			if (type == COLLIDERS)
				label = static_cast<ComponentColliders*>(component)->entries.at(index).shape;
			if (type == JOINTS)
				label = static_cast<ComponentJoints*>(component)->entries.at(index).shape;
			return label + " #" + std::to_string(index + 1);
		}
		return "Component";
	}
} // namespace

InspectorPlay::InspectorPlay(ModuleScene& s, Authoring::Project& p) : scene(s), project(p), types(p.Types())
{
	project.lastKeep = {};
	Index(scene.Authored(), original);
}

InspectorPlay* InspectorPlay::Current(ModuleScene& scene)
{
	return dynamic_cast<InspectorPlay*>(scene.inspection.get());
}

const InspectorPlay::Json& InspectorPlay::Types() const
{
	return types;
}

bool InspectorPlay::Any() const
{
	return !keep.empty();
}

void InspectorPlay::Remove(const std::string& key)
{
	keep.erase(key);
}

void InspectorPlay::RemoveObject(const std::string& object)
{
	std::erase_if(keep, [&](const std::pair<const std::string, Authoring::KeepItem>& pair)
	{
		return pair.second.object == object;
	});
}

std::vector<std::string> InspectorPlay::Keys(GameObject& object, CO_TYPE type, const std::string& entry) const
{
	std::vector<std::string> keys;
	std::map<std::string, GameObject*>::const_iterator found = original.find(object.uuid);
	if (captured || found == original.end())
		return keys;
	GameObject* source = found->second;
	std::function<bool(GameObject*)>& locked = SceneProperties::Instance()->locked;
	if (locked && locked(source))
		return keys;
	if (type == NONE)
		keys.push_back(object.uuid);
	for (std::pair<const CO_TYPE, Component*>& kindEntry : object.components)
	{
		const CO_TYPE& kind = kindEntry.first;
		Component*& component = kindEntry.second;
		if (type != NONE && type != kind)
			continue;
		Component* old = source->GetComponent(kind);
		if (!old || old->uuid != component->uuid)
			continue;
		if (entry.empty())
			keys.push_back(component->uuid);
		std::vector<std::string> valid = Entries(*old);
		for (std::string& id : Entries(*component))
		{
			if ((entry.empty() || entry == id) && std::ranges::find(valid, id) != valid.end())
				keys.push_back(id);
		}
	}
	return keys;
}

InspectorPlay::State InspectorPlay::Get(GameObject& object, CO_TYPE type, const std::string& entry) const
{
	std::vector<std::string> keys = Keys(object, type, entry);
	if (keys.empty())
		return State::Unavailable;
	std::ptrdiff_t count = std::ranges::count_if(keys, [&](std::string& key)
	{
		return keep.contains(key);
	});
	if (count == 0)
		return State::Off;
	return count == keys.size() ? State::On : State::Mixed;
}

void InspectorPlay::Set(GameObject& object, CO_TYPE type, const std::string& entry, bool enabled)
{
	for (std::string& key : Keys(object, type, entry))
	{
		if (!enabled)
		{
			Remove(key);
			continue;
		}
		GameObject& source = *original.at(object.uuid);
		std::string name = source.name;
		for (GameObject* parent = source.parent; parent && parent->parent; parent = parent->parent)
		{
			name = parent->name + " / " + name;
		}
		keep[key] = {object.uuid, name, Label(source, key)};
	}
}

void InspectorPlay::Skip(const std::string& key, const std::string& reason)
{
	std::map<std::string, Authoring::KeepItem>::iterator found = keep.find(key);
	if (found == keep.end())
		return;
	Authoring::KeepItem& item = found->second;
	Append(item.skipped, reason);
	Warning(item.name + " / " + item.label + ": " + reason);
}

void InspectorPlay::SkipObject(const std::string& object, const std::string& reason)
{
	for (const std::pair<const std::string, Authoring::KeepItem>& keyEntry : keep)
	{
		const std::string& key = keyEntry.first;
		const Authoring::KeepItem& item = keyEntry.second;
		if (item.object == object)
			Skip(key, reason);
	}
}

void InspectorPlay::CaptureScript(const std::string& object, Json& entry, const Json& values)
{
	const std::string key = entry.at("instanceId");
	if (!values.contains(key))
	{
		Skip(key, "Script values were unavailable");
		return;
	}
	const nlohmann::ordered_json& state = values.at(key);
	entry["enabled"] = state.at("enabled");

	const std::string name = entry.at("className");
	if (!types.contains(name))
	{
		Skip(key, "Script definition was unavailable");
		return;
	}
	const nlohmann::ordered_json& fields = state.at("values");
	const nlohmann::ordered_json& saved = entry.at("fields");
	for (const NlohmannUtilities::Item<nlohmann::ordered_json>& fieldEntry : types.at(name).at("fields").items())
	{
		const std::string& field = fieldEntry.key();
		nlohmann::ordered_json& shape = fieldEntry.value();
		if (shape.at("hidden"))
			continue;
		if (!fields.contains(field))
		{
			Skip(key, field + " was unavailable");
			continue;
		}
		const nlohmann::ordered_json& value = fields.at(field);
		const nlohmann::ordered_json& initial = saved.contains(field) ? saved.at(field).at("value") : shape.at("default");
		if (value.contains("error"))
			Skip(key, field + " could not be read");
		else if (value != initial)
		{
			changes[object]["scripts"][key][field] = {{"type", shape.at("type")}, {"value", value}};
		}
	}
}

void InspectorPlay::CaptureEntries(GameObject& object, CO_TYPE type, Json& entries, const Json& live, const Json& values)
{
	for (nlohmann::ordered_json& entry : entries)
	{
		const std::string key = entry.at("instanceId");
		if (!keep.contains(key))
			continue;
		nlohmann::ordered_json::const_iterator match = std::ranges::find_if(live, [&](const Json& row)
		{
			return row.at("instanceId") == key;
		});
		if (match == live.end())
		{
			Skip(key, "Entry removed during Play");
			continue;
		}
		if (type == SCRIPT)
		{
			CaptureScript(object.uuid, entry, values);
			continue;
		}
		if (entry.at("shape") != match->at("shape"))
		{
			Skip(key, "Entry type changed during Play");
			continue;
		}

		std::string target = match->value("connected", "");
		nlohmann::ordered_json updated = *match;
		if (!target.empty() && !original.contains(target))
		{
			Skip(key, "Joint target exists only in Play");
			updated["connected"] = entry.at("connected");
		}
		entry = std::move(updated);
	}
}

void InspectorPlay::CaptureComponent(GameObject& object, Component& source, Component& current, const Json& values)
{
	const CO_TYPE type = source.type;
	const bool all = keep.contains(source.uuid);
	if (!all && type != SCRIPT && type != JOINTS && type != COLLIDERS && type != AUDIO_SOURCE)
		return;

	const nlohmann::ordered_json previous = source.Save();
	nlohmann::ordered_json data = current.Save();
	if (previous.contains("Entries"))
	{
		nlohmann::ordered_json entries = std::move(data.at("Entries"));
		data = previous;
		if (all)
			data["Active"] = current.active;
		CaptureEntries(object, type, data.at("Entries"), entries, values);
	}
	else if (type == CAMERA)
	{
		if (data.at("Main_camera") != previous.at("Main_camera"))
			Skip(source.uuid, "Main camera assignment stays in the scene");
		data["Main_camera"] = previous.at("Main_camera");
		if (data.at("Main_camera") && data.at("Camera").at("renderMode") == 2)
		{
			data["Camera"]["renderMode"] = previous.at("Camera").at("renderMode");
			Skip(source.uuid, "The main camera must render to the screen");
		}
	}
	else if (type == PARTICLE_EMITTER)
	{
		MaterialSlot& slot = static_cast<ComponentParticleEmitter&>(current).materialSlot;
		if (std::shared_ptr<Material> material = slot.GetSharedMaterial())
		{
			changes[object.uuid]["particleMaterial"] = material->Save();
			if (!ResourceProperties::Instance()->Find<ResourceMaterial>(slot.MaterialId().c_str()))
				data["Burst"]["material"] = previous.at("Burst").value("material", "");
		}
	}
	else if (type == MESH_RENDERER)
	{
		ComponentMeshRenderer& renderer = static_cast<ComponentMeshRenderer&>(current);
		ResourceProperties* pool = ResourceProperties::Instance();
		std::string mesh = data.value("Mesh Uuid", "");
		if (!mesh.empty() && !pool->Find<ResourceMesh>(mesh.c_str()))
		{
			if (mesh != previous.value("Mesh Uuid", ""))
				Skip(source.uuid, "Mesh is unavailable outside Play");
			data["Mesh Uuid"] = previous.value("Mesh Uuid", "");
			data["Model Uuid"] = previous.value("Model Uuid", "");
		}
		std::shared_ptr<Material> material = renderer.GetSharedMaterial();
		if (material)
		{
			changes[object.uuid]["material"] = material->Save();
			if (!pool->Find<ResourceMaterial>(renderer.MaterialId().c_str()))
				data["Material Uuid"] = static_cast<ComponentMeshRenderer&>(source).MaterialId();
		}
	}

	if (data != previous)
		changes[object.uuid]["components"].push_back(std::move(data));
}

// Capture immediately before teardown (including the first scene switch).
// Do not run OnDestroy, release transient materials or step physics first.
void InspectorPlay::Capture() noexcept
{
	if (captured)
		return;
	captured = true;
	if (keep.empty())
		return;
	try
	{
		std::map<std::string, GameObject*> live;
		Index(SceneProperties::Instance()->root, live);
		nlohmann::ordered_json ids = Json::array();
		for (std::pair<const std::string, GameObject*>& idEntry : live)
		{
			const std::string& id = idEntry.first;
			GameObject*& node = idEntry.second;
			if (!original.contains(id))
				continue;
			if (ComponentScript* scripts = node->GetComponent<ComponentScript>(SCRIPT))
				for (ScriptEntry& entry : scripts->entries)
					if (keep.contains(entry.instanceId))
						ids.push_back(entry.instanceId);
		}
		Json values;
		if (!ids.empty() && Scripts::Running())
		{
			try
			{
				values = Scripts::Invoke({{"op", "inspect"}, {"ids", ids}});
			}
			catch (const std::exception& e)
			{
				Warning(e.what());
			}
		}

		std::set<std::string> objects;
		for (const std::pair<const std::string, Authoring::KeepItem>& keyEntry : keep)
		{
			const Authoring::KeepItem& item = keyEntry.second;
			objects.insert(item.object);
		}
		for (const std::string& id : objects)
		{
			GameObject* old = original.at(id);
			std::map<std::string, GameObject*>::iterator found = live.find(id);
			if (found == live.end())
			{
				SkipObject(id, "Object removed during Play");
				continue;
			}
			GameObject* node = found->second;
			std::function<bool(GameObject*)>& locked = SceneProperties::Instance()->locked;
			if (locked && locked(old))
			{
				SkipObject(id, "Object is locked");
				continue;
			}
			if (keep.contains(id))
				changes[id]["node"] = NodeValues(*node);
			for (std::pair<const CO_TYPE, Component*>& typeEntry : old->components)
			{
				const CO_TYPE& type = typeEntry.first;
				Component*& source = typeEntry.second;
				Component* current = node->GetComponent(type);
				if (!current || current->uuid != source->uuid)
				{
					Skip(source->uuid, "Component removed or replaced during Play");
					for (const std::string& key : Entries(*source))
					{
						Skip(key, "Component removed or replaced during Play");
					}
					continue;
				}
				if (type == TRANSFORM && old->parent && (!node->parent || node->parent->uuid != old->parent->uuid))
				{
					Skip(current->uuid, "Transform parent changed during Play");
					continue;
				}
				CaptureComponent(*old, *source, *current, values);
			}
		}
	}
	catch (const std::exception& e)
	{
		for (const std::pair<const std::string, Authoring::KeepItem>& keyEntry : keep)
		{
			const std::string& key = keyEntry.first;
			Skip(key, e.what());
		}
	}
}

void InspectorPlay::Changed(const std::string& key, const Json& before, const Json& after)
{
	std::map<std::string, Authoring::KeepItem>::iterator item = keep.find(key);
	if (item == keep.end())
		return;
	std::string& fields = item->second.changed;
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& fieldEntry : before.items())
	{
		const std::string& field = fieldEntry.key();
		const nlohmann::ordered_json& value = fieldEntry.value();
		if (field == "Entries")
			continue;
		if (value.is_object() && after.contains(field) && after.at(field).is_object())
		{
			Changed(key, value, after.at(field));
		}
		else if (!after.contains(field) || value != after.at(field))
			Append(fields, field);
	}
	for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& fieldEntry : after.items())
	{
		const std::string& field = fieldEntry.key();
		if (!before.contains(field) && field != "Entries")
			Append(fields, field);
	}
}

void InspectorPlay::ApplyComponent(GameObject& object, Json& data)
{
	const CO_TYPE type = data.at("Type").get<CO_TYPE>();
	Component* component = object.GetComponent(type);
	const bool whole = keep.contains(component->uuid);
	if (!whole && !data.contains("Entries"))
		return;
	const nlohmann::ordered_json before = component->Save();
	// A game scene switch may have captured the original scene before the
	// user removed a choice. Only apply entries that are still checked.
	if (data.contains("Entries"))
	{
		if (!whole)
			data["Active"] = before.at("Active");
		nlohmann::ordered_json& entries = data.at("Entries");
		for (size_t i = 0; i < entries.size(); ++i)
		{
			if (!keep.contains(entries.at(i).at("instanceId").get<std::string>()))
				entries.at(i) = before.at("Entries").at(i);
		}
		if (data == before)
			return;
	}
	if (type == MESH_RENDERER && data.value("Mesh Uuid", "").empty())
		static_cast<ComponentMeshRenderer*>(component)->AssignMesh("");
	component->Load({data});
	const nlohmann::ordered_json after = component->Save();
	Changed(component->uuid, before, after);
	if (after.contains("Entries"))
	{
		const nlohmann::ordered_json& entries = after.at("Entries");
		for (size_t i = 0; i < entries.size(); ++i)
		{
			const nlohmann::ordered_json& entry = entries.at(i);
			Changed(entry.at("instanceId"), before.at("Entries").at(i), entry);
		}
	}
}

void InspectorPlay::Apply() noexcept
{
	if (keep.empty())
		return;
	// Mutate the restored objects in place. The normal history capture sees a
	// single scene edit and existing selection, UUIDs and prefab links survive.
	for (std::pair<const std::string, nlohmann::ordered_json>& idEntry : changes)
	{
		const std::string& id = idEntry.first;
		nlohmann::ordered_json& row = idEntry.second;
		try
		{
			GameObject* node = original.at(id);
			if (row.contains("node") && keep.contains(id))
			{
				const nlohmann::ordered_json before = NodeValues(*node);
				nlohmann::ordered_json& state = row.at("node");
				node->name = state.at("name");
				node->active = state.at("active");
				node->layer = state.at("layer");
				if (!node->parent)
				{
					nlohmann::ordered_json& color = state.at("ambient");
					node->ambient = float3(color.at("X"), color.at("Y"), color.at("Z"));
				}
				Changed(id, before, NodeValues(*node));
			}
			for (nlohmann::ordered_json& data : row["components"])
			{
				ApplyComponent(*node, data);
			}
			auto applyMaterial = [&](const std::string& key, MaterialSlot& slot, const Json& saved)
			{
				if (!keep.contains(key))
					return;
				const std::string before = slot.MaterialId();
				try
				{
					MaterialEditor::ApplySnapshot(slot, saved);
					if (slot.MaterialId() != before)
						Append(keep.at(key).changed, "private material");
				}
				catch (const std::exception& e)
				{
					Skip(key, e.what());
				}
			};
			if (row.contains("material"))
			{
				ComponentMeshRenderer* renderer = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
				applyMaterial(renderer->uuid, renderer->Slot(), row.at("material"));
			}
			if (row.contains("particleMaterial"))
			{
				ComponentParticleEmitter* emitter = node->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER);
				applyMaterial(emitter->uuid, emitter->materialSlot, row.at("particleMaterial"));
			}
		}
		catch (const std::exception& e)
		{
			SkipObject(id, e.what());
		}
	}

	// SetField resolves references against the restored scene. Never leak
	// transient objects or references to a discarded instance into an asset.
	for (std::pair<const std::string, nlohmann::ordered_json>& idEntry : changes)
	{
		const std::string& id = idEntry.first;
		nlohmann::ordered_json& row = idEntry.second;
		try
		{
			if (!row.contains("scripts"))
				continue;
			ComponentScript* scripts = original.at(id)->GetComponent<ComponentScript>(SCRIPT);
			if (!scripts)
				continue;
			const nlohmann::ordered_json& current = project.Types();
			for (const NlohmannUtilities::Item<nlohmann::ordered_json>& keyEntry : row.at("scripts").items())
			{
				const std::string& key = keyEntry.key();
				nlohmann::ordered_json& edits = keyEntry.value();
				if (!keep.contains(key))
					continue;
				std::vector<ScriptEntry>::iterator entry = std::ranges::find(scripts->entries, key, &ScriptEntry::instanceId);
				if (entry == scripts->entries.end())
				{
					Skip(key, "Script entry no longer exists");
					continue;
				}
				if (!current.contains(entry->className))
				{
					Skip(key, "Script definition changed during Play");
					continue;
				}
				const nlohmann::ordered_json& fields = current.at(entry->className).at("fields");
				for (const NlohmannUtilities::Item<nlohmann::ordered_json>& fieldEntry : edits.items())
				{
					const std::string& field = fieldEntry.key();
					nlohmann::ordered_json& edit = fieldEntry.value();
					if (!fields.contains(field) || fields.at(field).at("type") != edit.at("type"))
					{
						Skip(key, field + " changed definition during Play");
						continue;
					}
					Authoring::Result result = project.SetField(scene, key, field, edit.at("value"));
					if (result.ok)
						Append(keep.at(key).changed, field);
					else
						Skip(key, field + " (" + result.Message() + ")");
				}
			}
		}
		catch (const std::exception& e)
		{
			SkipObject(id, e.what());
		}
	}
	project.lastKeep = {scene.generation, std::move(keep)};
	if (!changes.empty() && ProjectHistory::current)
		ProjectHistory::current->PlayBoundary(scene);
}

const std::map<std::string, Authoring::KeepItem>& InspectorPlay::Items() const
{
	return keep;
}

bool InspectorPlay::Captured() const
{
	return captured;
}
