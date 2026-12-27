#include "AudioTypes.h"
#include "InspectorPlay.h"
#include "Authoring.h"
#include "ProjectHistory.h"
#include "GameObject.h"
#include "ComponentScript.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentMeshRenderer.h"
#include "Material.h"
#include "MaterialEditor.h"
#include "ModuleResources.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include <algorithm>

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
} // namespace

InspectorPlay::InspectorPlay(ModuleScene& s, Authoring::Project& p) : scene(s), project(p), types(p.Types())
{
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
	return !keep.empty() || !changes.empty();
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
		if (enabled)
			keep.insert(key);
		else
			keep.erase(key);
	}
}

void InspectorPlay::CaptureScript(const std::string& object, Json& entry, const Json& values)
{
	const std::string key = entry.at("instanceId");
	if (!values.contains(key)) return;
	const auto& state = values.at(key);
	entry["enabled"] = state.at("enabled");

	const std::string name = entry.at("className");
	if (!types.contains(name)) return;
	const auto& fields = state.at("values");
	const auto& saved = entry.at("fields");
	for (const auto& [field, shape] : types.at(name).at("fields").items())
	{
		if (shape.at("hidden") || !fields.contains(field)) continue;
		const auto& value = fields.at(field);
		const auto& initial = saved.contains(field) ? saved.at(field).at("value") : shape.at("default");
		if (value != initial && !value.contains("error"))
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
		if (match == live.end()) continue;
		if (type == SCRIPT)
		{
			CaptureScript(object.uuid, entry, values);
			continue;
		}
		if (entry.at("shape") != match->at("shape")) continue;

		auto target = match->value("connected", "");
		auto updated = *match;
		if (!target.empty() && !original.contains(target))
		{
			Warning("Skipped a runtime-only joint reference on " + object.name);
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
		data["Main_camera"] = previous.at("Main_camera");
		if (data.at("Main_camera") && data.at("Camera").at("renderMode") == 2)
		{
			data["Camera"]["renderMode"] = previous.at("Camera").at("renderMode");
			Warning("Kept the original main camera on screen.");
		}
	}
	else if (type == MESH_RENDERER)
	{
		auto& renderer = static_cast<ComponentMeshRenderer&>(current);
		auto* pool = ResourceProperties::Instance();
		auto mesh = data.value("Mesh Uuid", "");
		if (!mesh.empty() && !pool->Find<ResourceMesh>(mesh.c_str()))
		{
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

		for (auto& [id, old] : original)
		{
			auto found = live.find(id);
			if (found == live.end()) continue;
			auto* node = found->second;
			auto& locked = SceneProperties::Instance()->locked;
			if (locked && locked(old)) continue;
			if (keep.contains(id))
			{
				changes[id]["node"] = {{"name", node->name},
									   {"active", node->active},
									   {"layer", node->layer},
									   {"ambient", SettingValues::FromVector(node->ambient)}};
			}
			for (auto& [type, source] : old->components)
			{
				auto* current = node->GetComponent(type);
				if (!current || current->uuid != source->uuid) continue;
				if (type == TRANSFORM && old->parent && (!node->parent || node->parent->uuid != old->parent->uuid))
				{
					if (keep.contains(current->uuid)) Warning("Skipped a transform with a different parent: " + old->name);
					continue;
				}
				CaptureComponent(*old, *source, *current, values);
			}
		}
	}
	catch (const std::exception& e)
	{
		Warning(e.what());
	}
	keep.clear();
}

void InspectorPlay::Apply() noexcept
{
	if (changes.empty()) return;
	// Mutate the restored objects in place. The normal history capture sees a
	// single scene edit and existing selection, UUIDs and prefab links survive.
	for (auto& [id, row] : changes)
	{
		try
		{
			auto* node = original.at(id);
			if (row.contains("node"))
			{
				auto& state = row.at("node");
				node->name = state.at("name");
				node->active = state.at("active");
				node->layer = state.at("layer");
				if (!node->parent)
				{
					auto& color = state.at("ambient");
					node->ambient = float3(color.at("X"), color.at("Y"), color.at("Z"));
				}
			}
			for (auto& data : row["components"])
			{
				auto type = data.at("Type").get<CO_TYPE>();
				auto* component = node->GetComponent(type);
				if (type == MESH_RENDERER && data.value("Mesh Uuid", "").empty())
					static_cast<ComponentMeshRenderer*>(component)->AssignMesh("");
				component->Load({data});
			}
			if (row.contains("material"))
			{
				auto* renderer = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
				MaterialEditor::ApplySnapshot(*renderer, row.at("material"));
			}
		}
		catch (const std::exception& e)
		{
			Warning(e.what());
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
				auto entry = std::ranges::find(scripts->entries, key, &ScriptEntry::instanceId);
				if (entry == scripts->entries.end()) continue;
				if (!current.contains(entry->className))
				{
					Warning("Skipped a script whose definition changed during Play: " + entry->className);
					continue;
				}
				const auto& fields = current.at(entry->className).at("fields");
				for (auto& [field, edit] : edits.items())
				{
					if (!fields.contains(field) || fields.at(field).at("type") != edit.at("type"))
					{
						Warning("Skipped a field whose definition changed during Play: " + field);
						continue;
					}
					auto result = project.SetField(scene, key, field, edit.at("value"));
					if (!result.ok) Warning(result.Message());
				}
			}
		}
		catch (const std::exception& e)
		{
			Warning(e.what());
		}
	}
	if (ProjectHistory::current) ProjectHistory::current->PlayBoundary(scene);
}
