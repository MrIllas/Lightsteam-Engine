#include "ModuleAudio.h"
#include "Tools/NlohmannUtilities.h"
#include "ComponentUI.h"
#include "Globals.h"
#include "Authoring.h"
#include "InspectorPlay.h"
#include "ProjectHistory.h"
#include "EditorHierarchy.h"
#include "PlayerAPI.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include <set>
#include "Application.h"
#include "ComponentScript.h"
#include "GameBuilder.h"
#include "GameObject.h"
#include "GameTime.h"
#include "LSUUID.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "SceneFormat.h"
#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>

namespace Authoring
{
	namespace
	{
		Result Error(std::string code, std::string text, std::string id = {}, std::string field = {})
		{
			return {false, {{"code", code}, {"message", text}, {"instanceId", id}, {"field", field}, {"severity", "Error"}}};
		}
		Result Done()
		{
			return {true, Json::object()};
		}
		Result GetMode()
		{
			return Error("LS403", "This operation requires Edit mode on the engine thread");
		}
		ComponentScript* Locate(GameObject* o, const std::string& id, size_t& index)
		{
			if (ComponentScript* c = o->GetComponent<ComponentScript>(SCRIPT))
			{
				for (size_t i = 0; i < c->entries.size(); i++)
				{
					if (c->entries[i].instanceId == id)
					{
						index = i;
						return c;
					}
				}
			}
			for (GameObject* child : o->children)
			{
				if (ComponentScript* c = Locate(child, id, index))
					return c;
			}
			return nullptr;
		}
		bool Contains(const Json& values, const Json& value)
		{
			return std::find(values.begin(), values.end(), value) != values.end();
		}

		CO_TYPE NativeType(const std::string& name)
		{
			if (name == "Lightsteam.Transform")
				return TRANSFORM;
			if (name == "Lightsteam.MeshRenderer")
				return MESH_RENDERER;
			if (name == "Lightsteam.Light")
				return LIGHT;
			if (name.starts_with("Lightsteam.UI."))
				return UI::Type(name.substr(14));
			if (name == "Lightsteam.AudioSource")
				return AUDIO_SOURCE;
			if (name == "Lightsteam.AudioListener")
				return AUDIO_LISTENER;
			if (name == "Lightsteam.Animator")
				return ANIMATOR;
			if (name == "Lightsteam.Director")
				return DIRECTOR;
			if (name == "Lightsteam.ParticleEmitter")
				return PARTICLE_EMITTER;
			if (name == "Lightsteam.MusicPlayer")
				return MUSIC_PLAYER;
			if (name == "Lightsteam.Camera")
				return CAMERA;
			if (name == "Lightsteam.Rigidbody")
				return RIGIDBODY;
			if (name == "Lightsteam.CharacterController")
				return CHARACTER_CONTROLLER;
			if (!name.starts_with("Lightsteam."))
				return NONE;
			const std::string shape = name.substr(std::size("Lightsteam.") - 1);
			if (ComponentColliders::IsShape(shape))
				return COLLIDERS;
			if (ComponentJoints::IsShape(shape))
				return JOINTS;
			return NONE;
		}

		// Colliders and joints are entries of one component that can repeat.
		bool MatchesEntry(int component, const Json& entry, const std::string& type)
		{
			if (component == AUDIO_SOURCE)
				return type == "Lightsteam.AudioSource";
			if (component != COLLIDERS && component != JOINTS)
				return false;
			const char* base = component == COLLIDERS ? "Lightsteam.Collider" : "Lightsteam.Joint";
			return type == base || type == "Lightsteam." + entry.value("shape", "");
		}

		bool Dependency(const Json& object, const Json& classes, const std::string& name, const std::string& ignore = {})
		{
			CO_TYPE type = NativeType(name);
			for (const nlohmann::ordered_json& c : object.at("Components"))
			{
				const int kind = c.at("Type");
				if (kind == type && kind != COLLIDERS && kind != JOINTS)
					return true;
				if (kind == CHARACTER_CONTROLLER && name == "Lightsteam.Collider")
					return true;
				if (kind == COLLIDERS || kind == JOINTS || kind == AUDIO_SOURCE)
				{
					for (const nlohmann::ordered_json& entry : c.at("Entries"))
					{
						if (MatchesEntry(kind, entry, name))
							return true;
					}
				}
				if (c.at("Type") == SCRIPT)
				{
					for (const nlohmann::ordered_json& entry : c.at("Entries"))
					{
						std::string t = entry.value("className", "");
						if (entry.at("instanceId") != ignore && classes.contains(t) && Contains(classes.at(t).at("bases"), name))
							return true;
					}
				}
			}
			return false;
		}

		void CheckCurve(const Json& field, const Json& curve)
		{
			for (const char* wrap : {"PreWrapMode", "PostWrapMode"})
			{
				if (!Contains(field.at("choices"), curve.at(wrap)))
					throw std::runtime_error("Unknown wrap mode");
			}
			if (!curve.at("Keys").is_array())
				throw std::runtime_error("Expected a list of keys");
			for (const nlohmann::ordered_json& key : curve.at("Keys"))
			{
				for (const char* part : {"Time", "Value", "InTangent", "OutTangent"})
				{
					const nlohmann::ordered_json& number = key.at(part);
					if (!number.is_number() || !(std::abs(number.get<double>()) <= FLT_MAX))
						throw std::runtime_error("Expected finite curve keys");
				}
			}
		}

		using ResourceCheck = std::function<void(std::string, RESOURCE_TYPE)>;
		void CheckValue(const Json& field, const Json& value, const Json& objects, const Json& classes, const ResourceCheck& resource)
		{
			std::string kind = field.at("kind").get<std::string>();
			std::string type = field.at("type").get<std::string>();
			if (value.is_null() &&
				(kind == "object" || kind == "script" || kind == "component" || kind == "resource" || kind == "string" ||
					kind == "collection" || kind == "curve"))
				return;
			if (kind == "number" && value.is_number())
			{
				long double n = value.get<long double>();
				if (field.value("integral", false) && !value.is_number_integer())
					throw std::runtime_error("Use an integer");
				if (std::isfinite(n) && (!field.contains("min") || n >= field.at("min").get<long double>()) &&
					(!field.contains("max") || n <= field.at("max").get<long double>()) && (type != "System.Single" || std::abs(n) <= FLT_MAX))
					return;
				throw std::runtime_error("Value outside the allowed range");
			}
			if (kind == "bool" && value.is_boolean())
				return;
			if (kind == "string" && value.is_string())
				return;
			if (kind == "enum" && Contains(field.at("choices"), value))
				return;
			if (kind == "vector" && value.is_object() && field.at("axes").size() == value.size())
			{
				const bool integral = field.value("integral", false);
				for (const nlohmann::ordered_json& axis : field.at("axes"))
				{
					const nlohmann::ordered_json& number = value.at(axis.get<std::string>());
					if (!number.is_number())
						throw std::runtime_error("Expected numeric coordinates");
					if (integral && (!number.is_number_integer() || number.get<double>() < INT_MIN || number.get<double>() > INT_MAX))
					{
						throw std::runtime_error("Expected 32-bit integer coordinates");
					}
				}
				return;
			}
			if (kind == "group" && value.is_object() && field.at("parts").size() == value.size())
			{
				for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& nameEntry : field.at("parts").items())
				{
					const std::string& name = nameEntry.key();
					const nlohmann::ordered_json& part = nameEntry.value();
					CheckValue(part, value.at(name), objects, classes, resource);
				}
				return;
			}
			if (kind == "curve" && value.is_object())
			{
				CheckCurve(field, value);
				return;
			}
			if (kind == "collection" && value.is_array())
			{
				for (const nlohmann::ordered_json& item : value)
				{
					CheckValue(field.at("element"), item, objects, classes, resource);
				}
				return;
			}
			if (kind == "resource" && value.is_string() && value != "")
			{
				RESOURCE_TYPE expected = ResourceType(type);
				if (resource)
					resource(value, expected);
				else
				{
					std::map<std::string, Resource*>& pool = ResourceProperties::Instance()->resources;
					if (!pool.contains(value) || !pool.at(value) || IsEditorDocument(pool.at(value)->GetType()) ||
						(expected != RESOURCE_TYPE::UNKNOWN && pool.at(value)->GetType() != expected &&
							!(expected == RESOURCE_TYPE::TEXTURE && pool.at(value)->GetType() == RESOURCE_TYPE::RENDER_TEXTURE)))
					{
						throw std::runtime_error("Select an existing " + type + " asset");
					}
				}
				return;
			}
			if (value.is_string())
			{
				for (const nlohmann::ordered_json& o : objects)
				{
					if (o.at("UUID") == value && kind == "object")
						return;
					if (kind == "component" && FindReferences(o, type).contains(value))
						return;
					for (const nlohmann::ordered_json& c : o.at("Components"))
					{
						if (c.at("Type") == SCRIPT && kind == "script")
						{
							for (const nlohmann::ordered_json& e : c.at("Entries"))
							{
								std::string name = e.at("className").get<std::string>();
								if (e.at("instanceId") == value && classes.contains(name) && Contains(classes.at(name).at("bases"), type))
									return;
							}
						}
					}
				}
			}
			throw std::runtime_error("Expected " + type + " or a compatible selection");
		}
	}

	RESOURCE_TYPE ResourceType(const std::string& name)
	{
		static const std::map<std::string, RESOURCE_TYPE> types = {{"Lightsteam.AudioClip", RESOURCE_TYPE::AUDIO_CLIP},
			{"Lightsteam.AudioPlaylist", RESOURCE_TYPE::AUDIO_PLAYLIST}, {"Lightsteam.RenderTexture", RESOURCE_TYPE::RENDER_TEXTURE},
			{"Lightsteam.Skybox", RESOURCE_TYPE::SKYBOX}, {"Lightsteam.PostProcessingProfile", RESOURCE_TYPE::RENDER_PROFILE},
			{"Lightsteam.Texture", RESOURCE_TYPE::TEXTURE}, {"Lightsteam.Material", RESOURCE_TYPE::MATERIAL},
			{"Lightsteam.Shader", RESOURCE_TYPE::SHADER}, {"Lightsteam.Prefab", RESOURCE_TYPE::PREFAB},
			{"Lightsteam.Mesh", RESOURCE_TYPE::MESH}};
		const std::map<std::string, RESOURCE_TYPE>::const_iterator found = types.find(name);
		return found == types.end() ? RESOURCE_TYPE::UNKNOWN : found->second;
	}

	std::map<std::string, std::string> FindReferences(const Json& object, const std::string& type)
	{
		std::map<std::string, std::string> result;
		for (const nlohmann::ordered_json& component : object.at("Components"))
		{
			const int kind = component.at("Type");
			if (kind == COLLIDERS || kind == JOINTS || kind == AUDIO_SOURCE)
			{
				for (const nlohmann::ordered_json& entry : component.at("Entries"))
				{
					if (MatchesEntry(kind, entry, type))
						result[entry.at("instanceId")] = entry.at("shape");
				}
			}
			else if (kind == CHARACTER_CONTROLLER)
			{
				// Scripts see the controller as a collider, so it has an ID of its own.
				if (type == "Lightsteam.CharacterController" || type == "Lightsteam.Collider")
					result[component.at("UUID")] = "CharacterController";
			}
			else if (NativeType(type) == kind)
				result[object.at("UUID")] = "";
		}
		return result;
	}

	Json Project::Assets() const
	{
		Json result = Json::array();
		for (std::pair<const std::string, Resource*>& idEntry : ResourceProperties::Instance()->resources)
		{
			const std::string& id = idEntry.first;
			Resource*& res = idEntry.second;
			if (res)
			{
				result.push_back({{"id", id}, {"path", res->GetAssetsFile()}, {"name", res->GetName()}, {"type", res->GetType()}});
			}
		}
		for (const std::pair<const std::string, Authoring::Document>& pathEntry : files)
		{
			const std::string& path = pathEntry.first;
			const Authoring::Document& d = pathEntry.second;
			result.push_back({{"id", d.id}, {"path", path}, {"name", path}, {"type", RESOURCE_TYPE::SCRIPT}});
		}
		return result;
	}
	Json Project::Inspect(ModuleScene& scene, bool authored) const
	{
		bool runtime = scene.Playing() && !authored;
		return {{"runtime", runtime}, {"live", runtime && Scripts::Running() ? Scripts::Invoke({{"op", "inspect"}}) : Json::object()},
			{"path", scene.Path(authored)}, {"playing", scene.Playing()}, {"paused", GameTime::IsPaused()},
			{"objects", Scripts::Snapshot(runtime ? SceneProperties::Instance()->root : scene.Authored())}};
	}
	void Project::DrawGizmos(Application& app, const std::string& selected, const Json& filters)
	{
		try
		{
			Scripts::DrawGizmos(app, dll, selected, [&](const std::string& id, const Json& values)
			{
				if (values.empty())
					return;
				size_t index;
				ComponentScript* component = Locate(app.scene->Authored(), id, index);
				if (!component)
					throw std::runtime_error("Missing gizmo owner");
				SceneProperties* props = SceneProperties::Instance();
				if (props->locked && props->locked(component->owner))
					return;
				nlohmann::ordered_json& fields = component->entries[index].fields;
				nlohmann::ordered_json before = fields;
				for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : values.items())
				{
					const std::string& key = keyEntry.key();
					const nlohmann::ordered_json& value = keyEntry.value();
					Authoring::Result result = SetField(*app.scene, id, key, value);
					if (!result.ok)
					{
						fields = std::move(before);
						throw std::runtime_error(result.Message());
					}
				}
			}, filters);
		}
		catch (const std::exception& e)
		{
			LOG(LOG_TYPE::ERRO, "Gizmos: %s", e.what());
		}
	}

	Result Project::Attach(ModuleScene& scene, std::string object, std::string type, GameObject* prefabRoot)
	{
		if (!Main() || scene.Playing())
			return GetMode();
		GameObject* o = Scripts::Find(prefabRoot ? prefabRoot : scene.Authored(), object);
		if (!o || !classes.contains(type))
			return Error("LS404", "Choose an existing object and compiled behaviour");
		nlohmann::ordered_json objectData = o->Save();
		std::set<std::string> active;
		std::vector<std::string> plan;
		auto schedule = [&](auto& self, const std::string& name) -> void
		{
			if (!active.insert(name).second)
				throw std::runtime_error("Circular dependency: " + name);
			if (!NativeType(name))
			{
				if (!classes.contains(name))
					throw std::runtime_error("Unknown dependency: " + name);
				nlohmann::ordered_json& info = classes.at(name);
				if (info.contains("uniqueBase") && info.at("uniqueBase").is_string())
				{
					std::string limit = info.at("uniqueBase").get<std::string>();
					if (Dependency(objectData, classes, limit) ||
						std::ranges::any_of(plan, [&](std::string& other)
					{
						return classes.contains(other) && Contains(classes.at(other).at("bases"), limit);
					}))
						throw std::runtime_error("Duplicate component: " + limit);
				}
				if (info.contains("requires"))
				{
					for (nlohmann::ordered_json& req : info.at("requires"))
					{
						std::string required = req.get<std::string>();
						if (!Dependency(objectData, classes, required) && std::find(plan.begin(), plan.end(), required) == plan.end())
							self(self, required);
					}
				}
			}
			active.erase(name);
			plan.push_back(name);
		};
		try
		{
			schedule(schedule, type);
		}
		catch (const std::exception& e)
		{
			return Error("LS422", e.what());
		}
		ComponentScript* c = o->GetComponent<ComponentScript>(SCRIPT);
		if (!c)
			c = static_cast<ComponentScript*>(o->CreateComponent(SCRIPT));
		for (std::string& name : plan)
		{
			CO_TYPE kind = NativeType(name);
			if (kind == COLLIDERS)
				ComponentColliders::Add(o, name.substr(11));
			else if (kind == JOINTS)
				ComponentJoints::Add(o, name.substr(11));
			else if (kind != NONE)
			{
				if (kind != TRANSFORM && !o->GetComponent(TRANSFORM))
					o->CreateComponent(TRANSFORM);
				if (!o->GetComponent(kind))
					o->CreateComponent(kind);
			}
			else
				c->entries.push_back({LS_UUID::Generate(), classes.at(name).at("assetId"), name});
		}
		return {true, Json(c->entries.back())};
	}
	Result Project::ChangeScript(ModuleScene& scene, std::string id, Change change, std::string type, GameObject* prefabRoot)
	{
		if (!Main() || scene.Playing())
			return GetMode();
		size_t i;
		ComponentScript* c = Locate(prefabRoot ? prefabRoot : scene.Authored(), id, i);
		if (!c)
			return Error("LS404", "Unknown script instance", id);
		std::vector<ScriptEntry>& entries = c->entries;
		ScriptEntry& e = entries[i];
		switch (change)
		{
			case Change::Remove:
				entries.erase(entries.begin() + i);
				break;
			case Change::Up:
				if (i)
					std::swap(e, entries[i - 1]);
				break;
			case Change::Down:
				if (i + 1 < entries.size())
					std::swap(e, entries[i + 1]);
				break;
			case Change::Reassign:
				if (!classes.contains(type))
					return Error("LS404", "Select a compiled behaviour", id);
				e.assetId = classes.at(type).at("assetId");
				e.className = type;
				break;
			default:
				e.enabled = change == Change::Enable;
		}
		return Done();
	}

	bool Project::IsReferenceField(const Json& shape)
	{
		const nlohmann::ordered_json* leaf = &shape;
		while (leaf->contains("element"))
		{
			leaf = &leaf->at("element");
		}
		const nlohmann::ordered_json& kind = leaf->at("kind");
		return kind == "object" || kind == "component" || kind == "script";
	}

	void Project::CheckField(const Json& shape, const Json& value, const Json& objects, const Json& types)
	{
		CheckValue(shape, value, objects, types, {});
	}

	Result Project::SetField(ModuleScene& scene, std::string id, std::string key, Json value, GameObject* prefabRoot)
	{
		if (!Main() || scene.Playing())
			return GetMode();
		size_t i;
		GameObject* root = prefabRoot ? prefabRoot : scene.Authored();
		ComponentScript* c = Locate(root, id, i);
		if (!c)
			return Error("LS404", "Unknown script instance", id, key);
		ScriptEntry& e = c->entries[i];
		if (!classes.contains(e.className) || classes.at(e.className).at("assetId") != e.assetId ||
			!classes.at(e.className).at("fields").contains(key))
			return Error("LS404", "Missing behaviour or field", id, key);
		nlohmann::ordered_json& field = classes.at(e.className).at("fields").at(key);
		try
		{
			CheckValue(field, value, Scripts::Snapshot(root), classes, {});
		}
		catch (const std::exception& ex)
		{
			Authoring::Result result = Error("LS422", ex.what(), id, key);
			result.data["expected"] = field;
			return result;
		}
		e.fields[key] = {{"type", field.at("type")}, {"value", std::move(value)}, {"reference", IsReferenceField(field)}};
		return Done();
	}
	Result Project::Validate(const Json& objects, ResourceCheck resource) const
	{
		for (const nlohmann::ordered_json& o : objects)
		{
			for (const nlohmann::ordered_json& c : o.at("Components"))
			{
				if (c.at("Type") == SCRIPT)
				{
					for (const nlohmann::ordered_json& entry : c.at("Entries"))
					{
						std::string name = entry.at("className").get<std::string>(), id = entry.at("instanceId").get<std::string>();
						if (!classes.contains(name) || classes.at(name).at("assetId") != entry.at("assetId"))
						{
							return Error("LS404", "Missing script " + name + " on " + o.at("Name").get<std::string>(), id);
						}
						const nlohmann::ordered_json& info = classes.at(name);
						if (info.contains("uniqueBase") && info.at("uniqueBase").is_string() &&
							Dependency(o, classes, info.at("uniqueBase"), id))
						{
							return Error("LS422", "Duplicate component " + name, id);
						}
						if (info.contains("requires"))
						{
							for (const nlohmann::ordered_json& req : info.at("requires"))
							{
								if (!Dependency(o, classes, req, id))
									return Error("LS422", name + " requires " + req.get<std::string>(), id);
							}
						}
						const nlohmann::ordered_json& schema = info.at("fields");
						for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : entry.at("fields").items())
						{
							const std::string& key = keyEntry.key();
							const nlohmann::ordered_json& field = keyEntry.value();
							if (!schema.contains(key) || schema.at(key).at("type") != field.at("type"))
							{
								return Error("LS410", "Missing or incompatible saved field " + name + "." + key, id, key);
							}
							try
							{
								CheckValue(schema.at(key), field.at("value"), objects, classes, resource);
							}
							catch (const std::exception& ex)
							{
								return Error("LS422", name + "." + key + ": " + ex.what(), id, key);
							}
						}
					}
				}
			}
		}
		return Done();
	}
	Result Project::ResetField(ModuleScene& scene, std::string id, std::string key, GameObject* prefabRoot)
	{
		if (!Main() || scene.Playing())
			return GetMode();
		size_t i;
		ComponentScript* c = Locate(prefabRoot ? prefabRoot : scene.Authored(), id, i);
		if (!c || !c->entries[i].fields.contains(key))
			return Error("LS404", "Unknown field override", id, key);
		c->entries[i].fields.erase(key);
		return Done();
	}
	Result Project::Build(const GameBuilder::Settings& settings)
	try
	{
		if (!Main())
			return GetMode();
		std::filesystem::path exe = GameBuilder::Build(settings);
		return {true, {{"executable", exe.string()}}};
	}
	catch (const std::exception& e)
	{
		return Error("LS501", e.what());
	}

	Result Project::SceneFile(ModuleScene& scene, const std::string& path, bool save)
	try
	{
		if (!Main() || scene.Playing())
			return GetMode();
		if (save && !FileSystemProperties::Instance()->CanUserWrite(path))
		{
			return Error("LS403", "Save the scene in a writable Library folder");
		}
		if (!SceneFormat::IsAssetPath(path))
		{
			return Error("LS400", "Choose a .sc file in a project asset folder");
		}
		if (save ? scene.SaveScene(path) : scene.LoadScene(path))
			return Done();
		Authoring::Result result = Error("LS500", scene.LastError());
		result.data["path"] = path;
		return result;
	}
	catch (const std::exception& e)
	{
		return Error("LS500", e.what());
	}

	Result Project::Duplicate(ModuleScene& scene, std::string id)
	try
	{
		if (!Main() || scene.Playing())
			return GetMode();
		GameObject* o = Scripts::Find(scene.Authored(), id);
		if (!o || !o->parent)
			return Error("LS404", "Choose a non-root object");
		nlohmann::ordered_json data = Scripts::Snapshot(o);
		data[0].erase("Parent_UUID");
		for (nlohmann::ordered_json& node : data)
		{
			for (nlohmann::ordered_json& c : node["Components"])
			{
				if (c.at("Type") == CAMERA)
					c["Main_camera"] = false;
			}
		}
		std::unique_ptr<GameObject> copy = SceneFormat::Instantiate(data, true);
		std::string fresh = copy->uuid;
		const std::string name = EditorHierarchy::UniqueName(o->parent, o->name);
		copy->name = name;
		o->parent->AddChildren(copy.release());
		return {true, {{"id", fresh}, {"name", name}}};
	}
	catch (const std::exception& e)
	{
		return Error("LS500", e.what());
	}
	Result Project::SetControl(ModuleScene& scene, Control command)
	try
	{
		if (!Main() || scene.Playing() == (command == Control::Play))
			return Error("LS403", "Invalid Play state or thread");
		switch (command)
		{
			case Control::Play:
			{
				Authoring::Result checked = Verify();
				if (!checked.ok)
					return checked;
				GameBuilder::Settings settings = GameBuilder::LoadSettings();
				std::vector<std::string>& paths = settings.game.scenes;
				std::erase_if(paths, [&](std::string& p)
				{
					return std::find(settings.disabledScenes.begin(), settings.disabledScenes.end(), p) != settings.disabledScenes.end();
				});
				if (Authoring::Result valid = Validate(Scripts::Snapshot(scene.Authored())); !valid.ok)
					return valid;
				if (ProjectHistory::current)
					ProjectHistory::current->PlayBoundary(scene);
				PlayerAPI::BeginPlay(settings.game);
				try
				{
					scene.Play(paths, dll);
				}
				catch (...)
				{
					PlayerAPI::EndPlay();
					throw;
				}
				scene.inspection = std::make_unique<InspectorPlay>(scene, *this);
				break;
			}
			case Control::Stop:
				scene.Stop();
				break;
			case Control::Pause:
				GameTime::Pause();
				scene.app->audio->Pause(true);
				break;
			case Control::Resume:
				GameTime::Unpause();
				scene.app->audio->Pause(false);
				break;
			case Control::Tick:
				if (!GameTime::IsPaused())
					return Error("LS403", "Pause before Tick");
				scene.Step(1.f / 60, true);
				break;
		}
		return Done();
	}
	catch (const std::exception& e)
	{
		return Error("LS500", e.what());
	}
}

const std::map<std::string, Authoring::Document>& Authoring::Project::Buffers() const
{
	return files;
}

const Authoring::Json& Authoring::Project::Types() const
{
	return classes;
}

namespace Authoring
{
	bool Document::Dirty() const
	{
		return conflict || text != disk;
	}

	std::string Result::Message() const
	{
		return data.value("message", "");
	}

	std::string Project::Assembly() const
	{
		return dll;
	}

	uint64_t Project::Version() const
	{
		return revision;
	}

	bool Project::Busy() const
	{
		return job.Valid();
	}

	bool Project::Contained() const
	{
		return contained;
	}

	bool Project::Main() const
	{
		return std::this_thread::get_id() == thread;
	}
}
