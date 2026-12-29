#include "AudioTypes.h"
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
		for (auto* child : node->children)
			Index(child, objects);
	}

	void Warning(const std::string& message)
	{
		LOG(LOG_TYPE::ATTENTION, "Keep on Stop: %s", message.c_str());
	}

	void Append(std::string& text, const std::string& detail)
	{
		if (!text.empty()) text += ", ";
		text += detail;
	}

	Json NodeValues(const GameObject& node)
	{
		Json values = {{"name", node.name}, {"active", node.active}, {"layer", node.layer}};
		if (!node.parent) values["ambient"] = SettingValues::FromVector(node.ambient);
		return values;
	}

	// Entries are independent targets, even when several share one shape or class.
	std::vector<std::string> Entries(Component& component)
	{
		std::vector<std::string> result;
		auto collect = [&](const auto& entries)
		{
			for (const auto& entry : entries)
				result.push_back(entry.instanceId);
		};
		switch (component.type)
		{
			case SCRIPT:
				collect(static_cast<ComponentScript&>(component).entries);
				break;
			case AUDIO_SOURCE:
				for (auto& item : static_cast<ComponentAudio&>(component).settings) result.push_back(item.at("instanceId"));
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
		if (key == object.uuid) return "Node properties";
		for (auto& [type, component] : object.components)
		{
			std::string label = ComponentTypeToString(type);
			const auto entries = Entries(*component);
			if (key == component->uuid) return entries.empty() ? label : label + " enabled";
			auto found = std::ranges::find(entries, key);
			if (found == entries.end()) continue;
			const auto index = found - entries.begin();
			if (type == SCRIPT) label = static_cast<ComponentScript*>(component)->entries.at(index).className;
			if (type == COLLIDERS) label = static_cast<ComponentColliders*>(component)->entries.at(index).shape;
			if (type == JOINTS) label = static_cast<ComponentJoints*>(component)->entries.at(index).shape;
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
	std::erase_if(keep, [&](const auto& pair) { return pair.second.object == object; });
}

std::vector<std::string> InspectorPlay::Keys(GameObject& object, CO_TYPE type, const std::string& entry) const
{
	std::vector<std::string> keys;
	auto found = original.find(object.uuid);
	if (captured || found == original.end()) return keys;
	auto* source = found->second;
	auto& locked = SceneProperties::Instance()->locked;
	if (locked && locked(source)) return keys;
	if (type == NONE) keys.push_back(object.uuid);
	for (auto& [kind, component] : object.components)
	{
		if (type != NONE && type != kind) continue;
		auto* old = source->GetComponent(kind);
		if (!old || old->uuid != component->uuid) continue;
		if (entry.empty()) keys.push_back(component->uuid);
		auto valid = Entries(*old);
		for (auto& id : Entries(*component))
		{
			if ((entry.empty() || entry == id) && std::ranges::find(valid, id) != valid.end()) keys.push_back(id);
		}
	}
	return keys;
}

InspectorPlay::State InspectorPlay::Get(GameObject& object, CO_TYPE type, const std::string& entry) const
{
	auto keys = Keys(object, type, entry);
	if (keys.empty()) return State::Unavailable;
	auto count = std::ranges::count_if(keys, [&](auto& key) { return keep.contains(key); });
	if (count == 0) return State::Off;
	return count == keys.size() ? State::On : State::Mixed;
}

void InspectorPlay::Set(GameObject& object, CO_TYPE type, const std::string& entry, bool enabled)
{
	for (auto& key : Keys(object, type, entry))
	{
		if (!enabled)
		{
			Remove(key);
			continue;
		}
		auto& source = *original.at(object.uuid);
		auto name = source.name;
		for (auto* parent = source.parent; parent && parent->parent; parent = parent->parent)
		{
			name = parent->name + " / " + name;
		}
		keep[key] = {object.uuid, name, Label(source, key)};
	}
}

void InspectorPlay::Skip(const std::string& key, const std::string& reason)
{
	auto found = keep.find(key);
	if (found == keep.end()) return;
	auto& item = found->second;
	Append(item.skipped, reason);
	Warning(item.name + " / " + item.label + ": " + reason);
}

void InspectorPlay::SkipObject(const std::string& object, const std::string& reason)
{
	for (const auto& [key, item] : keep)
	{
		if (item.object == object) Skip(key, reason);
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
	const auto& state = values.at(key);
	entry["enabled"] = state.at("enabled");

	const std::string name = entry.at("className");
	if (!types.contains(name))
	{
		Skip(key, "Script definition was unavailable");
		return;
	}
	const auto& fields = state.at("values");
	const auto& saved = entry.at("fields");
	for (const auto& [field, shape] : types.at(name).at("fields").items())
	{
		if (shape.at("hidden")) continue;
		if (!fields.contains(field))
		{
			Skip(key, field + " was unavailable");
			continue;
		}
		const auto& value = fields.at(field);
		const auto& initial = saved.contains(field) ? saved.at(field).at("value") : shape.at("default");
		if (value.contains("error")) Skip(key, field + " could not be read");
		else if (value != initial)
		{
			changes[object]["scripts"][key][field] = {{"type", shape.at("type")}, {"value", value}};
		}
	}
}

void InspectorPlay::CaptureEntries(GameObject& object, CO_TYPE type, Json& entries, const Json& live, const Json& values)
{
	for (auto& entry : entries)
	{
		const std::string key = entry.at("instanceId");
		if (!keep.contains(key)) continue;
		auto match = std::ranges::find_if(live, [&](const Json& row) { return row.at("instanceId") == key; });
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

		auto target = match->value("connected", "");
		auto updated = *match;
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
	const auto type = source.type;
	const bool all = keep.contains(source.uuid);
	if (!all && type != SCRIPT && type != JOINTS && type != COLLIDERS && type != AUDIO_SOURCE) return;

	const auto previous = source.Save();
	auto data = current.Save();
	if (previous.contains("Entries"))
	{
		auto entries = std::move(data.at("Entries"));
		data = previous;
		if (all) data["Active"] = current.active;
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
		auto& slot = static_cast<ComponentParticleEmitter&>(current).materialSlot;
		if (auto material = slot.GetSharedMaterial())
		{
			changes[object.uuid]["particleMaterial"] = material->Save();
			if (!ResourceProperties::Instance()->Find<ResourceMaterial>(slot.MaterialId().c_str()))
				data["Burst"]["material"] = previous.at("Burst").value("material", "");
		}
	}
	else if (type == MESH_RENDERER)
	{
		auto& renderer = static_cast<ComponentMeshRenderer&>(current);
		auto* pool = ResourceProperties::Instance();
		auto mesh = data.value("Mesh Uuid", "");
		if (!mesh.empty() && !pool->Find<ResourceMesh>(mesh.c_str()))
		{
			if (mesh != previous.value("Mesh Uuid", "")) Skip(source.uuid, "Mesh is unavailable outside Play");
			data["Mesh Uuid"] = previous.value("Mesh Uuid", "");
			data["Model Uuid"] = previous.value("Model Uuid", "");
		}
		auto material = renderer.GetSharedMaterial();
		if (material)
		{
			changes[object.uuid]["material"] = material->Save();
			if (!pool->Find<ResourceMaterial>(renderer.MaterialId().c_str()))
				data["Material Uuid"] = static_cast<ComponentMeshRenderer&>(source).MaterialId();
		}
	}

	if (data != previous) changes[object.uuid]["components"].push_back(std::move(data));
}

// Capture immediately before teardown (including the first scene switch).
// Do not run OnDestroy, release transient materials or step physics first.
void InspectorPlay::Capture() noexcept
{
	if (captured) return;
	captured = true;
	if (keep.empty()) return;
	try
	{
		std::map<std::string, GameObject*> live;
		Index(SceneProperties::Instance()->root, live);
		auto ids = Json::array();
		for (auto& [id, node] : live)
		{
			if (!original.contains(id)) continue;
			if (auto scripts = node->GetComponent<ComponentScript>(SCRIPT))
				for (auto& entry : scripts->entries)
					if (keep.contains(entry.instanceId)) ids.push_back(entry.instanceId);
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
		for (const auto& [key, item] : keep)
		{
			objects.insert(item.object);
		}
		for (const auto& id : objects)
		{
			auto* old = original.at(id);
			auto found = live.find(id);
			if (found == live.end())
			{
				SkipObject(id, "Object removed during Play");
				continue;
			}
			auto* node = found->second;
			auto& locked = SceneProperties::Instance()->locked;
			if (locked && locked(old))
			{
				SkipObject(id, "Object is locked");
				continue;
			}
			if (keep.contains(id)) changes[id]["node"] = NodeValues(*node);
			for (auto& [type, source] : old->components)
			{
				auto* current = node->GetComponent(type);
				if (!current || current->uuid != source->uuid)
				{
					Skip(source->uuid, "Component removed or replaced during Play");
					for (const auto& key : Entries(*source))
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
		for (const auto& [key, item] : keep)
		{
			Skip(key, e.what());
		}
	}
}

void InspectorPlay::Changed(const std::string& key, const Json& before, const Json& after)
{
	auto item = keep.find(key);
	if (item == keep.end()) return;
	auto& fields = item->second.changed;
	for (const auto& [field, value] : before.items())
	{
		if (field == "Entries") continue;
		if (value.is_object() && after.contains(field) && after.at(field).is_object())
		{
			Changed(key, value, after.at(field));
		}
		else if (!after.contains(field) || value != after.at(field)) Append(fields, field);
	}
	for (const auto& [field, value] : after.items())
	{
		if (!before.contains(field) && field != "Entries") Append(fields, field);
	}
}

void InspectorPlay::ApplyComponent(GameObject& object, Json& data)
{
	const auto type = data.at("Type").get<CO_TYPE>();
	auto* component = object.GetComponent(type);
	const bool whole = keep.contains(component->uuid);
	if (!whole && !data.contains("Entries")) return;
	const auto before = component->Save();
	// A game scene switch may have captured the original scene before the
	// user removed a choice. Only apply entries that are still checked.
	if (data.contains("Entries"))
	{
		if (!whole) data["Active"] = before.at("Active");
		auto& entries = data.at("Entries");
		for (size_t i = 0; i < entries.size(); ++i)
		{
			if (!keep.contains(entries.at(i).at("instanceId").get<std::string>()))
				entries.at(i) = before.at("Entries").at(i);
		}
		if (data == before) return;
	}
	if (type == MESH_RENDERER && data.value("Mesh Uuid", "").empty())
		static_cast<ComponentMeshRenderer*>(component)->AssignMesh("");
	component->Load({data});
	const auto after = component->Save();
	Changed(component->uuid, before, after);
	if (after.contains("Entries"))
	{
		const auto& entries = after.at("Entries");
		for (size_t i = 0; i < entries.size(); ++i)
		{
			const auto& entry = entries.at(i);
			Changed(entry.at("instanceId"), before.at("Entries").at(i), entry);
		}
	}
}

void InspectorPlay::Apply() noexcept
{
	if (keep.empty()) return;
	// Mutate the restored objects in place. The normal history capture sees a
	// single scene edit and existing selection, UUIDs and prefab links survive.
	for (auto& [id, row] : changes)
	{
		try
		{
			auto* node = original.at(id);
			if (row.contains("node") && keep.contains(id))
			{
				const auto before = NodeValues(*node);
				auto& state = row.at("node");
				node->name = state.at("name");
				node->active = state.at("active");
				node->layer = state.at("layer");
				if (!node->parent)
				{
					auto& color = state.at("ambient");
					node->ambient = float3(color.at("X"), color.at("Y"), color.at("Z"));
				}
				Changed(id, before, NodeValues(*node));
			}
			for (auto& data : row["components"])
			{
				ApplyComponent(*node, data);
			}
			auto applyMaterial = [&](const std::string& key, MaterialSlot& slot, const Json& saved)
			{
				if (!keep.contains(key)) return;
				const auto before = slot.MaterialId();
				try
				{
					MaterialEditor::ApplySnapshot(slot, saved);
					if (slot.MaterialId() != before) Append(keep.at(key).changed, "private material");
				}
				catch (const std::exception& e)
				{
					Skip(key, e.what());
				}
			};
			if (row.contains("material"))
			{
				auto* renderer = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
				applyMaterial(renderer->uuid, renderer->Slot(), row.at("material"));
			}
			if (row.contains("particleMaterial"))
			{
				auto* emitter = node->GetComponent<ComponentParticleEmitter>(PARTICLE_EMITTER);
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
	for (auto& [id, row] : changes)
	{
		try
		{
			if (!row.contains("scripts")) continue;
			auto* scripts = original.at(id)->GetComponent<ComponentScript>(SCRIPT);
			if (!scripts) continue;
			auto& current = project.Types();
			for (auto& [key, edits] : row.at("scripts").items())
			{
				if (!keep.contains(key)) continue;
				auto entry = std::ranges::find(scripts->entries, key, &ScriptEntry::instanceId);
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
				const auto& fields = current.at(entry->className).at("fields");
				for (auto& [field, edit] : edits.items())
				{
					if (!fields.contains(field) || fields.at(field).at("type") != edit.at("type"))
					{
						Skip(key, field + " changed definition during Play");
						continue;
					}
					auto result = project.SetField(scene, key, field, edit.at("value"));
					if (result.ok) Append(keep.at(key).changed, field);
					else Skip(key, field + " (" + result.Message() + ")");
				}
			}
		}
		catch (const std::exception& e)
		{
			SkipObject(id, e.what());
		}
	}
	project.lastKeep = {scene.generation, std::move(keep)};
	if (!changes.empty() && ProjectHistory::current) ProjectHistory::current->PlayBoundary(scene);
}
