#include "SceneFormat.h"
#include "Tools/NlohmannUtilities.h"
#include "BakedLighting.h"
#include "ComponentReflectionProbe.h"
#include "AnimationValidation.h"
#include "AudioTypes.h"
#include "Camera.h"
#include "ModuleFileSystem.h"
#include "Component.h"
#include "ComponentCharacterController.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "ComponentLight.h"
#include "ComponentRigidbody.h"
#include "ComponentUI.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "Prefabs.h"
#include "LSUUID.h"
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>

bool SceneFormat::IsAssetPath(const std::string& path)
{
	if (!FileSystemProperties::Instance()->IsAssetPath(path) || !path.ends_with(".sc") || path.contains("//") ||
		path.find_first_of("\\:\0", 0, 3) != path.npos)
		return false;

	std::filesystem::path current;
	for (const std::filesystem::path& part : std::filesystem::path(std::u8string(path.begin(), path.end())))
	{
		if (part == "." || part == ".." || part.native().ends_with(L' ') || part.native().ends_with(L'.'))
			return false;
		current /= part;
		DWORD attributes = GetFileAttributesW(current.c_str());
		if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
			return false;
	}
	return true;
}

void SceneFormat::Validate(const nlohmann::ordered_json& scene, bool requireCamera)
{
	const nlohmann::ordered_json& objects = scene.at("GameObjects");
	if (!objects.is_array() || objects.empty())
		throw std::runtime_error("Empty scene.");
	std::set<std::string> ids;
	std::set<std::string> instances;
	int cameras = 0;
	bool overlay = false;
	std::set<std::string> inactive;
	for (const nlohmann::ordered_json& object : objects)
	{
		std::string id = object.at("UUID").get<std::string>();
		std::string name = object.at("Name").get<std::string>();
		if (object.contains("Editor"))
		{
			const nlohmann::ordered_json& data = object.at("Editor");
			if (!data.is_object() || (data.contains("folder") && !data.at("folder").is_string()))
			{
				throw std::runtime_error("Invalid editor data on " + name);
			}
			if (data.contains("folders"))
			{
				const nlohmann::ordered_json& folders = data.at("folders");
				if (!folders.is_object())
					throw std::runtime_error("Invalid folders on " + name);
				for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& keyEntry : folders.items())
				{
					const std::string& key = keyEntry.key();
					const nlohmann::ordered_json& folder = keyEntry.value();
					if (key.empty() || !folder.at("name").is_string() || !folder.at("color").is_number_integer() || folder.at("color") < 0 ||
						folder.at("color") > 0xffffff || !folder.at("index").is_number_unsigned())
					{
						throw std::runtime_error("Invalid folder on " + name);
					}
					std::string parent = folder.at("parent").get<std::string>();
					for (int depth = 1; !parent.empty(); ++depth)
					{
						if (depth >= 128 || !folders.contains(parent))
							throw std::runtime_error("Invalid folder ancestry on " + name);
						parent = folders.at(parent).at("parent").get<std::string>();
					}
				}
			}
		}
		if (object.contains("Layer") && (!object.at("Layer").is_number_integer() || object.at("Layer") < 0 || object.at("Layer") > 31))
		{
			throw std::runtime_error(name + " has an invalid layer.");
		}
		if (object.contains("Lighting") && (!ids.empty() || !object.at("Lighting").is_string()))
			throw std::runtime_error("Lighting must reference an asset on the scene root.");
		if (object.contains("PostProcessing") && (!ids.empty() || !object.at("PostProcessing").is_string()))
			throw std::runtime_error("Post-processing must reference an asset on the scene root.");
		if (object.contains("LightProbes"))
		{
			if (!ids.empty())
				throw std::runtime_error("Light probes belong on the scene root.");
			LightProbeGrid probes(object.at("LightProbes"));
		}
		if (object.contains("Ambient"))
		{
			const nlohmann::ordered_json& color = object.at("Ambient");
			if (!color.is_array() || color.size() != 3 || !color[0].is_number() || !color[1].is_number() || !color[2].is_number())
			{
				throw std::runtime_error("The scene has an invalid ambient color.");
			}
		}
		if (ids.empty() ? object.contains("Parent_UUID") : !ids.contains(object.value("Parent_UUID", "")))
		{
			throw std::runtime_error(name + " has an invalid parent.");
		}
		if (id.empty() || !ids.insert(id).second)
			throw std::runtime_error("Duplicate or empty object UUID on " + name);
		if (!object.value("Active", true) || inactive.contains(object.value("Parent_UUID", "")))
			inactive.insert(id);
		const nlohmann::ordered_json& components = object.at("Components");
		if (!components.is_array())
			throw std::runtime_error(name + " has invalid components.");
		std::set<int> types;
		for (const nlohmann::ordered_json& component : components)
		{
			int type = component.at("Type");
			if (type == MESH_RENDERER && component.contains("Lightmap"))
			{
				BakedSurface surface(component.at("Lightmap"));
			}
			if (type == RETIRED_MATERIAL)
			{
				throw std::runtime_error(
					name + " uses the old Material component. Materials now belong to the Mesh Renderer, so this scene needs to be rebuilt.");
			}
			if (type <= NONE || type >= LAST || !types.insert(type).second)
			{
				throw std::runtime_error(name + " has a duplicate or unknown component.");
			}
			if (type == COLLIDERS)
			{
				if (!component.at("Entries").is_array())
					throw std::runtime_error("Invalid colliders on " + name);
				for (const nlohmann::ordered_json& entry : component.at("Entries"))
				{
					ColliderSettings shape = entry.get<ColliderSettings>();
					if (shape.instanceId.empty() || !instances.insert(shape.instanceId).second)
					{
						throw std::runtime_error("Duplicate or empty collider ID on " + name);
					}
				}
			}
			if (type == JOINTS)
			{
				if (!component.at("Entries").is_array())
					throw std::runtime_error("Invalid joints on " + name);
				for (const nlohmann::ordered_json& entry : component.at("Entries"))
				{
					JointSettings joint = entry.get<JointSettings>();
					if (joint.instanceId.empty() || !instances.insert(joint.instanceId).second)
					{
						throw std::runtime_error("Duplicate or empty joint ID on " + name);
					}
				}
			}
			if (type == UI_CANVAS && !inactive.contains(id) && component.value("Active", true) &&
				component.at("UI").value("mode", "") == "Overlay")
				overlay = true;
			if (type == REFLECTION_PROBE)
				ComponentReflectionProbe::Validate(component.at("ReflectionProbe"));
			if (type == LIGHT)
				LightSettings().Load(component.at("Light"));
			if (type == RIGIDBODY)
				RigidbodySettings().Load(component.at("Rigidbody"));
			if (type == CHARACTER_CONTROLLER)
				CharacterSettings().Load(component.at("Character"));
			if (type == ANIMATOR)
				Animation::ValidateSettings(component.at("Animator"), false);
			if (type == DIRECTOR)
				Animation::ValidateSettings(component.at("Timeline"), true);
			if (type == MUSIC_PLAYER || type == AUDIO_LISTENER)
			{
				nlohmann::ordered_json defaults = type == MUSIC_PLAYER ? Audio::Player() : Audio::Json{{"overrideCamera", false}};
				if (component.contains("Audio"))
					Audio::Patch(defaults, component.at("Audio"));
			}
			if (type == AUDIO_SOURCE)
			{
				if (!component.at("Entries").is_array())
					throw std::runtime_error("Invalid audio sources on " + name);
				for (const nlohmann::ordered_json& entry : component.at("Entries"))
				{
					std::string key = entry.at("instanceId").get<std::string>();
					if (key.empty() || !instances.insert(key).second)
						throw std::runtime_error("Duplicate audio source ID on " + name);
					nlohmann::ordered_json source = Audio::Source();
					nlohmann::ordered_json patch = Audio::Json(entry);
					if (patch.value("shape", "") != "AudioSource")
						throw std::runtime_error("Invalid AudioSource on " + name);
					patch.erase("shape");
					patch.erase("instanceId");
					Audio::Patch(source, patch);
				}
			}
			if (type == SCRIPT)
			{
				if (!component.at("Entries").is_array())
					throw std::runtime_error("Invalid scripts on " + name);
				for (const nlohmann::ordered_json& entry : component.at("Entries"))
				{
					std::string key = entry.at("instanceId").get<std::string>();
					if (key.empty() || !instances.insert(key).second || !entry.at("fields").is_object() || !entry.at("enabled").is_boolean() ||
						!entry.at("className").is_string() || !entry.at("assetId").is_string())
					{
						throw std::runtime_error("Invalid script entry on " + name);
					}
				}
			}
			if (type == CAMERA && component.contains("Camera"))
			{
				Camera lens;
				lens.Configure(component.at("Camera"));
				if (component.value("Main_camera", false) && lens.options.mode == CameraOptions::Mode::Texture)
					throw std::runtime_error("The main camera must render to the screen.");
			}
			if (type == CAMERA && component.value("Main_camera", false))
			{
				if (requireCamera && (inactive.contains(id) || !component.value("Active", false)))
				{
					throw std::runtime_error(name + " is the main camera but is disabled.");
				}
				++cameras;
			}
			if (type == TRANSFORM)
			{
				for (const char* key : {"Position", "Rotation", "Scale"})
				{
					const nlohmann::ordered_json& v = component.at(key);
					if (!v.is_array() || v.size() != 3 || !v[0].is_number() || !v[1].is_number() || !v[2].is_number())
					{
						throw std::runtime_error(name + " has an invalid " + key + ".");
					}
				}
			}
		}
		for (int type :
			{CAMERA, MESH_RENDERER, COLLIDERS, LIGHT, RIGIDBODY, CHARACTER_CONTROLLER, JOINTS, ANIMATOR, PARTICLE_EMITTER, REFLECTION_PROBE})
		{
			if (types.contains(type) && !types.contains(TRANSFORM))
				throw std::runtime_error(name + " needs a transform.");
		}
	}
	if (requireCamera && cameras != 1 && !(overlay && cameras == 0))
		throw std::runtime_error("Select exactly one active main camera.");
}

std::string SceneFormat::CreateAsset(const std::filesystem::path& project, const std::string& scenePath, const std::string& extension,
	RESOURCE_TYPE type, const nlohmann::ordered_json& data)
{
	namespace fs = std::filesystem;
	fs::path scene(std::u8string(scenePath.begin(), scenePath.end()));
	fs::path base = scene.parent_path() / scene.stem();
	for (unsigned i = 0; i < 10000; ++i)
	{
		fs::path path = base;
		if (i)
			path += " " + std::to_string(i);
		path += extension;
		fs::path meta = path;
		meta += ".meta";
		if (fs::exists(project / path) || fs::exists(project / meta))
			continue;
		const std::string id = LS_UUID::Generate();
		const std::u8string utf8 = path.generic_u8string();
		const std::u8string filename = path.stem().u8string();
		const nlohmann::ordered_json metadata = {{"Asset Filepath", std::string(utf8.begin(), utf8.end())}, {"Project Filepath", ""},
			{"UUID", id}, {"Name", std::string(filename.begin(), filename.end())}, {"Version", "1"}, {"Type", int(type)}};
		GameFiles::Write(project / path, data.dump(4));
		try
		{
			GameFiles::Write(project / meta, metadata.dump(4));
		}
		catch (...)
		{
			std::error_code ignored;
			fs::remove(project / path, ignored);
			throw;
		}
		return id;
	}
	throw std::runtime_error("Choose another name for the scene asset.");
}

nlohmann::ordered_json SceneFormat::CreateDefault(GraphicsPipeline pipeline)
{
	using Json = nlohmann::ordered_json;
	const std::string rootId = LS_UUID::Generate();
	const Json root = {{"Name", "Scene"}, {"UUID", rootId}, {"Components", Json::array()}};
	const Json transform = {{"Type", TRANSFORM}, {"UUID", LS_UUID::Generate()}, {"Active", true}, {"Position", {0.0, 0.0, 0.0}},
		{"Rotation", {0.0, 0.0, 0.0}}, {"Scale", {1.0, 1.0, 1.0}}};
	Json camera = {{"Type", CAMERA}, {"UUID", LS_UUID::Generate()}, {"Active", true}, {"Main_camera", true}};
	if (pipeline == GraphicsPipeline::Polyx)
		camera["Camera"] = {{"projection", 1}, {"orthographicSize", 2.5f}};
	LightSettings daylight;
	if (pipeline != GraphicsPipeline::Polyx)
	{
		camera["Camera"] = {{"daylight", 1.f}, {"clearFlags", int(CameraOptions::Clear::Skybox)}};
		daylight.intensity = 2.7f;
		daylight.shadows = true;
		daylight.shadow.resolution = 1024;
		daylight.shadow.distance = 48;
	}
	const Json node = {{"Name", "Main Camera"}, {"UUID", LS_UUID::Generate()}, {"Parent_UUID", rootId},
		{"Components", Json::array({transform, camera, Json{{"Type", AUDIO_LISTENER}, {"UUID", LS_UUID::Generate()}, {"Active", true}}})}};
	Json sunTransform = transform;
	sunTransform["UUID"] = LS_UUID::Generate();
	sunTransform["Position"] = {0.0, 3.0, 0.0};
	sunTransform["Rotation"] = {50.0, -30.0, 0.0};
	const Json light = {{"Type", LIGHT}, {"UUID", LS_UUID::Generate()}, {"Active", true}, {"Light", daylight.Save()}};
	const Json sun = {{"Name", "Directional Light"}, {"UUID", LS_UUID::Generate()}, {"Parent_UUID", rootId},
		{"Components", Json::array({sunTransform, light})}};
	Json scene = {{"GameObjects", Json::array({root, node, sun})}};
	Validate(scene, true);
	return scene;
}

std::unique_ptr<GameObject> SceneFormat::Instantiate(const nlohmann::ordered_json& objects, bool instance)
{
	// Resolve parent references by the serialized ID even when assigning new instance IDs.
	std::map<std::string, GameObject*> byId;
	std::unique_ptr<GameObject> root;
	std::map<std::string, std::string> fresh;
	if (instance)
	{
		for (const nlohmann::ordered_json& o : objects)
		{
			fresh[o.at("UUID")] = LS_UUID::Generate();
			for (const nlohmann::ordered_json& c : o.at("Components"))
			{
				if (c.contains("UUID"))
					fresh[c.at("UUID")] = LS_UUID::Generate();
				if (c.contains("Entries"))
				{
					for (const nlohmann::ordered_json& e : c.at("Entries"))
					{
						fresh[e.at("instanceId")] = LS_UUID::Generate();
					}
				}
			}
		}
	}
	for (const nlohmann::ordered_json& object : objects)
	{
		std::unique_ptr<GameObject> node = std::make_unique<GameObject>("", false);
		nlohmann::JsonData data;
		data.data = object;
		if (instance)
		{
			for (nlohmann::ordered_json& c : data.data["Components"])
			{
				c["UUID"] = c.contains("UUID") ? fresh.at(c.at("UUID")) : LS_UUID::Generate();
				UI::ForEachReference(c, [&](nlohmann::ordered_json& reference)
				{
					if (reference.is_string() && fresh.contains(reference))
						reference = fresh.at(reference);
				});
				if (c.at("Type") == ANIMATOR)
				{
					for (nlohmann::ordered_json& task : c.at("Animator").at("constraints"))
					{
						if (task.contains("targetNode") && fresh.contains(task.at("targetNode")))
							task["targetNode"] = fresh.at(task.at("targetNode"));
					}
				}
				if (c.at("Type") == DIRECTOR)
				{
					for (nlohmann::ordered_json& track : c.at("Timeline").at("tracks"))
					{
						for (const char* field : {"target", "source", "destination"})
						{
							if (track.contains(field) && fresh.contains(track.at(field)))
								track[field] = fresh.at(track.at(field));
						}
					}
				}
				if (!c.contains("Entries"))
					continue;
				for (nlohmann::ordered_json& e : c["Entries"])
				{
					e["instanceId"] = fresh.at(e.at("instanceId"));
					if (c.at("Type") == JOINTS && fresh.contains(e.at("connected")))
						e["connected"] = fresh.at(e.at("connected"));
					if (c.at("Type") != SCRIPT)
						continue;
					auto remap = [&](auto& self, nlohmann::ordered_json& v) -> void
					{
						if (v.is_array())
						{
							for (nlohmann::ordered_json& item : v)
							{
								self(self, item);
							}
						}
						if (v.is_string() && fresh.contains(v))
							v = fresh.at(v);
					};
					for (nlohmann::ordered_json& field : e["fields"])
					{
						if (field.value("reference", false))
							remap(remap, field["value"]);
					}
				}
			}
		}
		if (instance)
			Prefabs::RemapLink(data.data, fresh);
		node->Load(data);
		byId.emplace(node->uuid, node.get());
		if (instance)
			node->uuid = fresh.at(node->uuid);
		if (!root)
			root = std::move(node);
		else
		{
			byId.at(data.GetString("Parent_UUID"))->AddChildren(node.get());
			node.release();
		}
	}
	return root;
}
