#include "AudioTypes.h"
#include "Tools/NlohmannUtilities.h"
#include "ComponentUI.h"
#include "PrefabEditor.h"
#include "Prefabs.h"
#include "ModuleUI.h"
#include "ModuleEditor.h"
#include "AnimationEditor.h"
#include "Application.h"
#include "WindowAIChat.h"
#include "EmberMedia.h"
#include "WindowCodeEditor.h"
#include "JsonDocument.h"
#include "WindowConsole.h"
#include "WindowLibrary.h"
#include "WindowVault.h"
#include "WindowInspector.h"
#include "WindowProjectSettings.h"
#include "Loggs.h"
#include "SceneSettings.h"
#include "ModuleScene.h"
#include "ModuleCamera3D.h"
#include "ModuleFileSystem.h"
#include "ModuleRenderer3D.h"
#include "ModuleResources.h"
#include "ComponentTransform.h"
#include "ComponentMeshRenderer.h"
#include "ComponentLight.h"
#include "ComponentScript.h"
#include "ComponentColliders.h"
#include "ComponentJoints.h"
#include "EmberMaterials.h"
#include "EmberPhysics.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Gizmos/Gizmos.h"
#include "MeshImporter.h"
#include "ResourceModel.h"
#include "ResourceMesh.h"
#include "ResourceMaterial.h"
#include "ResourceTexture.h"
#include "CameraAsset.h"
#include "PostProfile.h"
#include "Primitives.h"
#include "ComponentAnimator.h"
#include "ComponentDirector.h"
#include "ShaderManager.h"
#include "RenderingPackage.h"
#include "ShaderAuthoring.h"
#include "ProjectFolder.h"
#include "ProjectCatalog.h"
#include "MathGeoLib/include/Math/MathFunc.h"
#include <algorithm>
#include <array>
#include <chrono>
#include "ProjectHistory.h"

using Ember::Json;
namespace fs = std::filesystem;

namespace
{
	void Require(bool ok, const char* message)
	{
		if (!ok)
			throw Ember::EditorIssue(message);
	}

	// Accepts an ID or a readable path and returns the ID, which is what scenes and assets store.
	std::string AssetReference(const Json& value, std::initializer_list<RESOURCE_TYPE> kinds)
	{
		std::string name = value.get<std::string>();
		if (name.empty())
			return {};
		for (std::pair<const std::string, Resource*>& idEntry : ResourceProperties::Instance()->resources)
		{
			const std::string& id = idEntry.first;
			Resource*& resource = idEntry.second;
			if (!resource || !std::ranges::contains(kinds, resource->GetType()))
				continue;
			FileSystemProperties* files = FileSystemProperties::Instance();
			if (files->IsProjectPath(resource->GetAssetsFile()) && !files->CanAIRead(resource->GetAssetsFile()))
				continue;
			if (name == id || !_stricmp(name.c_str(), resource->GetAssetsFile().c_str()))
				return id;
		}
		throw Ember::EditorIssue("Unknown asset, or the wrong type for this field: " + name);
	}

	const Json& CodeApiTypes()
	{
		// ApiSnapshot borrows this conversion from the authoring catalogue's ordered JSON.
		static const Json types = Authoring::Project::ApiTypes();
		return types;
	}

	Json Checked(const Authoring::Result& result)
	{
		if (!result.ok)
			throw std::runtime_error(result.Message());
		return result.data;
	}

	std::string GetField(const Json& args, const char* key)
	{
		std::string value = args.at(key).get<std::string>();
		Require(!value.empty() && value.find_first_of("\r\n\0", 0, 3) == value.npos, "Expected a non-empty single line.");
		return value;
	}

	constexpr unsigned aiEdit = FolderAccess::AIRead | FolderAccess::AIWrite;

	bool ShaderInclude(const std::string& path)
	{
		const std::string extension = Ember::Extension(path);
		return extension == ".hlsl" || extension == ".hlsli";
	}

	// Reject drive paths, alternate streams, traversal, junctions and links before any project I/O.
	fs::path ProjectPath(const std::string& value, unsigned required = FolderAccess::AIRead, bool readPackages = false)
	{
		const FileSystemProperties& files = *FileSystemProperties::Instance();
		const ProjectFolder* root = files.RootOf(value);
		Require(root && value != root->path, "Invalid project path.");
		Require(root != files.packagesFolder || readPackages, "Packages contains read-only engine resources. Use a project asset folder.");
		Require(value.find_first_of("\\:\0", 0, 3) == value.npos && !value.contains("//"), "Invalid project path.");
		Require((files.AccessOf(value) & required) == required, "This folder is not available to Ember.");
		std::filesystem::path path = Projects::FromUtf8(value);
		fs::path current;
		for (const std::filesystem::path& part : path)
		{
			Require(LibraryFiles::ValidName(Projects::Utf8(part)), "Invalid project path component.");
			current /= part;
			DWORD attr = GetFileAttributesW(current.c_str());
			Require(attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_REPARSE_POINT), "Linked paths are not supported.");
		}
		Require(_wcsicmp(path.extension().c_str(), L".meta") != 0, "Asset metadata is managed by the editor.");
		return path;
	}

	fs::path ScenePath(const std::string& value, unsigned required = FolderAccess::AIRead)
	{
		const std::filesystem::path path = ProjectPath(value, required);
		Require(path.extension() == ".sc", "Expected a .sc file in a project asset folder.");
		return path;
	}

	bool Accessible(const std::string& path)
	{
		const FileSystemProperties& files = *FileSystemProperties::Instance();
		return !files.IsProjectPath(path) || files.CanAIRead(path);
	}

	fs::path ImportSource(const Json& args, const fs::path& target)
	{
		const std::filesystem::path source = Projects::FromUtf8(GetField(args, "source"));
		Require(!Projects::InAssetVault(source), "Use vault_import for shared Vault assets.");
		Require(!Ember::InVault(source), "Use import_from_vault to move a chat attachment.");
		const std::string path = Ember::Utf8(target);
		const std::filesystem::path extension = target.extension();
		Require(source.is_absolute() && source.root_name().native().size() == 2 &&
				Ember::Extension(Projects::Utf8(source)) == Ember::Extension(path) &&
				(extension == ".fbx" || extension == ".glb" || extension == ".gltf" || extension == ".dae" || extension == ".png" ||
					extension == ".dds" || extension == ".hdr" || extension == ".wav" || extension == ".mp3" || extension == ".flac" ||
					extension == ".ogg" || Ember::DocumentFile(path)) &&
				fs::is_regular_file(source),
			"Select a local FBX, PNG, DDS, HDR, WAV, MP3, FLAC, OGG, Markdown, TXT or JSON file.");
		const std::filesystem::path relative = fs::canonical(source).lexically_relative(fs::canonical(fs::current_path()));
		Require(Accessible(Ember::Utf8(relative)), "This source file is not available to Ember.");
		return source;
	}

	float3 Vector3(const Json& args, const char* name, float3 fallback)
	{
		if (!args.contains(name))
			return fallback;
		const nlohmann::json& value = args.at(name);
		Require(value.is_array() && value.size() == 3, "Expected three coordinates.");
		float3 v(value.at(0).get<float>(), value.at(1).get<float>(), value.at(2).get<float>());
		Require(v.IsFinite(), "Expected finite coordinates.");
		return v;
	}

	Json Xyz(float3 v)
	{
		return Json::array({v.x, v.y, v.z});
	}

	GameObject* Object(GameObject* root, const std::string& id)
	{
		if (GameObject* found = Scripts::Find(root, id))
			return found;
		GameObject* match = nullptr;
		auto visit = [&](auto& self, GameObject* node) -> void
		{
			if (node->name == id)
			{
				Require(!match, "Ambiguous node name. Use the UUID from hierarchy.");
				match = node;
			}
			for (GameObject* child : node->children)
			{
				self(self, child);
			}
		};
		visit(visit, root);
		Require(match, "Unknown node. Use hierarchy to look up its UUID.");
		return match;
	}

	void CollectInstances(GameObject* node, const std::string& asset, std::vector<GameObject*>& instances)
	{
		if (node->prefab.contains("Asset") && node->prefab.at("Asset") == asset)
		{
			instances.push_back(node);
			return;
		}
		for (GameObject* child : node->children)
		{
			CollectInstances(child, asset, instances);
		}
	}

	CO_TYPE ParseComponent(const Json& args)
	{
		std::string name = GetField(args, "component");
		if (CO_TYPE type = UI::Type(name); type != NONE)
			return type;
		if (name == "transform")
			return TRANSFORM;
		if (name == "Animator")
			return ANIMATOR;
		if (name == "Director")
			return DIRECTOR;
		if (name == "ParticleEmitter")
			return PARTICLE_EMITTER;
		if (name == "mesh")
			return MESH_RENDERER;
		if (name == "light")
			return LIGHT;
		if (name == "camera")
			return CAMERA;
		if (name == "AudioSource")
			return AUDIO_SOURCE;
		if (name == "AudioListener")
			return AUDIO_LISTENER;
		if (name == "MusicPlayer")
			return MUSIC_PLAYER;
		if (const CO_TYPE physics = EmberPhysics::FindType(name))
			return physics;
		throw std::runtime_error(
			"Expected transform, mesh, light, camera, AudioSource, AudioListener, MusicPlayer, rigidbody, character, or a collider or joint type. Assign materials to a mesh with bind_asset.");
	}

	Json FolderPath(GameObject* owner, std::string folder)
	{
		Json path = Json::array();
		const nlohmann::ordered_json& folders = EditorHierarchy::Folders(owner);
		while (folders.contains(folder))
		{
			const nlohmann::ordered_json& item = folders.at(folder);
			path.push_back(item.at("name").get<std::string>());
			folder = item.at("parent");
		}
		std::reverse(path.begin(), path.end());
		return path;
	}

	std::string ResolveFolder(GameObject* owner, const Json& args)
	{
		EditorHierarchy& tree = EditorProperties::Instance()->hierarchy;
		Require(!tree.Locked(owner), "The parent is locked. Ask the user to unlock it.");
		if (!args.contains("folder"))
			return {};
		std::string parent;
		for (const nlohmann::json& item : args.at("folder"))
		{
			std::string name = item.get<std::string>();
			std::string found;
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& idEntry : EditorHierarchy::Folders(owner).items())
			{
				const std::string& id = idEntry.key();
				const nlohmann::ordered_json& folder = idEntry.value();
				if (folder.at("parent") != parent || folder.at("name") != name)
					continue;
				Require(found.empty(), "Ambiguous folder path. Inspect hierarchy before editing.");
				found = id;
			}
			if (found.empty())
				found = EditorHierarchy::AddFolder(owner, parent, name);
			Require(!tree.locked.contains(EditorHierarchy::Key(owner, found)), "The folder is locked. Ask the user to unlock it.");
			parent = found;
		}
		return parent;
	}

	bool HasComponent(GameObject* object, CO_TYPE type, const std::string& name)
	{
		if (type == NONE)
			return true;
		if (type == COLLIDERS)
		{
			ComponentColliders* colliders = object->GetComponent<ComponentColliders>(type);
			return colliders && std::ranges::contains(colliders->entries, name, &ColliderSettings::shape);
		}
		if (type == JOINTS)
		{
			ComponentJoints* joints = object->GetComponent<ComponentJoints>(type);
			return joints && std::ranges::contains(joints->entries, name, &JointSettings::shape);
		}
		return object->GetComponent(type) != nullptr;
	}

	Json Hierarchy(GameObject* root, const std::string& selected, const Ember::Step& step)
	{
		const nlohmann::json& args = step.args;
		EditorHierarchy& tree = EditorProperties::Instance()->hierarchy;
		Json nodes = Json::array();
		const bool overview = args.value("overview", false);
		const bool paged = step.resultBudget || args.contains("limit") || args.contains("offset");
		const uint64_t limit = args.value("limit", overview ? size_t{12} : size_t{100});
		const uint64_t offset = args.value("offset", size_t{});
		const std::string search = Ember::LowerCase(args.value("search", ""));
		const std::string component = args.value("component", "");
		CO_TYPE type = NONE;
		if (!component.empty())
			type = component == "script" ? SCRIPT : ParseComponent(args);

		// Reserve space for the page object, next offset and array delimiters.
		constexpr size_t pageOverhead = 64;
		size_t matched = 0, bytes = pageOverhead;
		bool more = false;
		GameObject* parent = args.contains("parent") ? Object(root, GetField(args, "parent")) : nullptr;
		auto append = [&](GameObject* o)
		{
			if (!search.empty() && !Ember::LowerCase(o->name).contains(search))
				return;
			if (!HasComponent(o, type, component))
				return;
			const std::string folder = EditorHierarchy::Folder(o);
			nlohmann::json path = folder.empty() ? Json::array() : FolderPath(o->parent, folder);
			if (args.contains("folder") && path != args.at("folder"))
				return;
			if (matched++ < offset)
				return;
			if ((paged || overview) && nodes.size() >= limit)
			{
				more = true;
				return;
			}
			Json row = {{"id", o->uuid}, {"name", o->name}, {"parent", o->parent ? o->parent->uuid : ""}, {"active", o->active},
				{"selected", o->uuid == selected}, {"hasTransform", o->GetComponent(TRANSFORM) != nullptr}};
			if (tree.Locked(o))
				row["locked"] = true;
			if (!path.empty())
				row["folder"] = std::move(path);
			for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& idEntry : EditorHierarchy::Folders(o).items())
			{
				const std::string& id = idEntry.key();
				const nlohmann::ordered_json& data = idEntry.value();
				if ((overview || paged) && row["folders"].size() >= 12)
				{
					row["moreFolders"] = true;
					break;
				}
				row["folders"].push_back(
					{{"path", FolderPath(o, id)}, {"color", data.at("color").get<int>()}, {"locked", tree.Inherited(o, id, tree.locked)}});
			}
			if (step.resultBudget)
			{
				size_t size = row.dump().size() + 1;
				if (size + pageOverhead > step.resultBudget)
				{
					row.erase("folders");
					row.erase("folder");
					row["detailsOmitted"] = true;
					size = row.dump().size() + 1;
					if (size + pageOverhead > step.resultBudget)
					{
						// Keep the UUID usable even if an imported name alone exceeds the page.
						row["name"] = "";
						size = row.dump().size() + 1;
					}
				}
				if (!nodes.empty() && bytes + size > step.resultBudget)
				{
					more = true;
					return;
				}
				bytes += size;
			}
			nodes.push_back(std::move(row));
		};
		auto visit = [&](auto& self, GameObject* o) -> void
		{
			append(o);
			if (parent && o != parent)
				return;
			for (GameObject* child : o->children)
			{
				if (more)
					break;
				self(self, child);
			}
		};
		visit(visit, parent ? parent : root);
		if (!paged)
			return nodes;
		Json page = Json::object();
		if (overview && !PrefabEditor::CurrentPath().empty() && Accessible(PrefabEditor::CurrentPath()))
			page["openPrefab"] = PrefabEditor::CurrentPath();
		if (more)
			page["nextOffset"] = offset + nodes.size();
		page["nodes"] = std::move(nodes);
		return page;
	}

	// Accept a readable path so the model does not have to copy a random resource ID.
	std::string ResolveAsset(const std::string& asset, const std::string& kind)
	{
		if (!asset.contains('/'))
			return asset;

		Require(Accessible(asset), "This asset is not available to Ember.");
		ResourceProperties* pool = ResourceProperties::Instance();
		if (kind == "mesh")
		{
			// Meshes loaded from metadata have no path of their own, their model does.
			for (ResourceModel* model : pool->GetResourcePool<ResourceModel>(RESOURCE_TYPE::MODEL))
			{
				if (model->GetAssetsFile() != asset)
					continue;
				Require(model->meshes.size() == 1, "This path does not have exactly one mesh. Use a mesh ID from assets.");
				return model->meshes.front()->GetUUID();
			}
			return asset;
		}

		return kind == "material" ? EmberMaterials::FindMaterial(asset).GetUUID() : EmberMaterials::FindShader(asset);
	}

	Json EditMaterial(GameObject* go, const Ember::Step& step)
	{
		const nlohmann::json& args = step.args;
		ResourceProperties* pool = ResourceProperties::Instance();
		ComponentMeshRenderer* renderer = go->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
		Require(renderer, "Add a mesh component first.");
		if (step.action == "material")
		{
			Require(!renderer->MaterialId().empty(), "No material is assigned. Use bind_asset.");
			return EmberMaterials::Edit(EmberMaterials::FindMaterial(renderer->MaterialId()), args, renderer);
		}
		const std::string kind = GetField(args, "component");
		const std::string id = ResolveAsset(GetField(args, "asset"), kind);
		if (kind == "mesh")
		{
			ResourceMesh* mesh = pool->Find<ResourceMesh>(id.c_str());
			Require(mesh && Accessible(mesh->GetAssetsFile()), "Select a mesh resource available to Ember.");
			renderer->AssignMesh(id);
		}
		else if (kind == "material")
		{
			if (renderer->MaterialId() == id)
				return "Already assigned";
			ResourceMaterial& selected = EmberMaterials::FindMaterial(id);
			if (!selected.Get())
				throw Ember::EditorIssue("The material cannot be read: " + selected.Problem());
			renderer->AssignMaterial(id);
		}
		else
		{
			Require(kind == "shader", "Expected mesh, material or shader.");
			Require(!renderer->MaterialId().empty(), "Assign a material first.");
			EmberMaterials::Edit(EmberMaterials::FindMaterial(renderer->MaterialId()), {{"shader", id}});
		}
		return "Assigned";
	}

	const Authoring::Json& ScriptField(const ScriptEntry& entry, const std::string& key)
	{
		const Authoring::Json& types = Authoring::GetProject().Types();
		Require(types.contains(entry.className) && types.at(entry.className).at("fields").contains(key), "Missing behaviour or field.");
		return types.at(entry.className).at("fields").at(key);
	}

	std::string LibraryPath(const Resource& resource)
	{
		if (const ResourceMesh* mesh = dynamic_cast<const ResourceMesh*>(&resource))
		{
			const ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(mesh->modelUuid.c_str());
			if (model)
				return model->GetAssetsFile();
		}
		return resource.GetAssetsFile();
	}

	std::string ScriptAsset(const std::string& name, RESOURCE_TYPE expected)
	{
		Require(!name.empty() && name.find('\0') == std::string::npos, "Choose a Library path or UUID. Use null to clear a reference.");
		const FileSystemProperties& files = *FileSystemProperties::Instance();
		std::string match;
		for (const std::pair<const std::string, Resource*>& item : ResourceProperties::Instance()->resources)
		{
			const Resource* resource = item.second;
			if (!resource)
				continue;
			const RESOURCE_TYPE kind = resource->GetType();
			if (IsEditorDocument(kind) || (kind != expected && expected != RESOURCE_TYPE::UNKNOWN &&
				!(expected == RESOURCE_TYPE::TEXTURE && kind == RESOURCE_TYPE::RENDER_TEXTURE)))
				continue;
			const std::string path = LibraryPath(*resource);
			if (item.first != name && _stricmp(path.c_str(), name.c_str()) != 0)
				continue;
			if (!files.CanAIRead(path))
				continue;
			if (item.first == name)
				return item.first;
			if (kind == RESOURCE_TYPE::MESH && expected == RESOURCE_TYPE::UNKNOWN)
				continue;
			Require(match.empty(), "Several resources match this path. Use the exact asset UUID from assets.");
			match = item.first;
		}
		Require(!match.empty(), "Choose a readable Library asset matching the script field type.");
		return match;
	}

	void ResolveScriptAssets(const Authoring::Json& field, Json& value)
	{
		if (value.is_null())
			return;
		if (field.at("kind") == "collection")
		{
			Require(value.is_array(), "Use an array of Library paths or UUIDs for this field.");
			for (Json& item : value)
				ResolveScriptAssets(field.at("element"), item);
			return;
		}
		Require(value.is_string(), "Expected an asset path or UUID.");
		value = ScriptAsset(value.get<std::string>(), Authoring::ResourceType(field.at("type").get<std::string>()));
	}

	std::string ScriptTarget(const Authoring::Json& field, GameObject* target)
	{
		const Authoring::Json& types = Authoring::GetProject().Types();
		const std::string type = field.at("type").get<std::string>();
		if (field.at("kind") == "object")
			return target->uuid;
		std::map<std::string, std::string> matches;
		if (field.at("kind") == "component")
			matches = Authoring::FindReferences(target->Save(), type);
		else if (field.at("kind") == "script")
		{
			if (ComponentScript* scripts = target->GetComponent<ComponentScript>(SCRIPT))
			{
				for (const ScriptEntry& candidate : scripts->entries)
				{
					if (!types.contains(candidate.className))
						continue;
					const Authoring::Json& bases = types.at(candidate.className).at("bases");
					if (std::find(bases.begin(), bases.end(), type) != bases.end())
						matches.emplace(candidate.instanceId, candidate.className);
				}
			}
		}
		else
			throw Ember::EditorIssue("Use target only for a single object, component or behaviour reference. Otherwise use value.");
		Require(!matches.empty(), "The target has no compatible component or behaviour.");
		Require(matches.size() == 1, "Several attachments match. Inspect the target and pass the exact instanceId as value.");
		return matches.begin()->first;
	}

	Json SceneAction(ModuleScene& scene, const Ember::Step& step, std::string& selected, std::shared_ptr<Camera>& view,
		GameObject* resolvedNode = nullptr, GameObject* resolvedParent = nullptr, GameObject* prefabRoot = nullptr)
	{
		using Authoring::Control;
		Authoring::Project& project = Authoring::GetProject();
		const nlohmann::json& a = step.args;
		const std::string& op = step.action;
		GameObject* root = prefabRoot ? prefabRoot : scene.Authored();
		if (op == "game_state")
		{
			return {{"playing", scene.Playing()}, {"paused", GameTime::IsPaused()}, {"frame", GameTime::GetFrameCount()},
				{"time", WorldTime::Get().elapsed}, {"gameTime", GameTime::GetElapsed()}, {"worldTime", WorldTime::Get().elapsed},
				{"worldScale", WorldTime::Get().scale}, {"worldPaused", WorldTime::Get().scale == 0},
				{"droppedTime", WorldTime::Get().droppedTime}, {"scene", scene.CurrentPath()}};
		}
		if (op == "play")
			return Checked(project.SetControl(scene, Control::Play));
		if (op == "pause")
			return Checked(project.SetControl(scene, Control::Pause));
		if (op == "stop")
			return Checked(project.SetControl(scene, Control::Stop));
		if (op == "resume")
			return Checked(project.SetControl(scene, Control::Resume));
		if (op == "tick")
			return Checked(project.SetControl(scene, Control::Tick));
		if (op == "hierarchy")
			return Hierarchy(root, selected, step);
		if (op == "scene_camera")
		{
			if (!view)
			{
				view = std::make_shared<Camera>();
				Camera& source = CameraProperties::Instance()->editorCamera;
				view->frustum = source.frustum;
				view->reference = source.reference;
			}
			Camera& cam = *view;
			const DrawMode drawMode = SceneSettings::ParseMode(a.value("drawMode", SceneSettings::ModeName(cam.drawMode)));
			const float3 pos = Vector3(a, "position", cam.frustum.pos);
			if (a.contains("target"))
			{
				float3 target = Vector3(a, "target", cam.reference);
				Require((target - pos).LengthSq() > 1e-8f, "Choose a target away from the camera position.");
				cam.Move(pos);
				cam.reference = target;
				cam.LookAt(target);
			}
			else
				cam.Move(pos);
			cam.drawMode = drawMode;
			return {{"position", Xyz(pos)}, {"direction", Xyz(cam.frustum.front)}, {"drawMode", SceneSettings::ModeName(drawMode)}};
		}
		if (op == "inspect")
		{
			GameObject* o = Object(root, GetField(a, "node"));
			nlohmann::ordered_json result = o->Save();
			if (UI::Part(o, UI_RECTTRANSFORM) && !scene.Playing())
			{
				ModuleUI& ui = *scene.app->ui;
				if (UI::Element* item = ui.Lookup(o->uuid))
				{
					UI::Rect box = item->box;
					UI::Rect visible = box.Intersect(item->clip);
					result["bounds"] = {box.x, box.y, box.w, box.h};
					result["clipped"] = visible.w < box.w || visible.h < box.h;
					result["overlaps"] = Json::array();
					for (UI::Canvas& canvas : ui.canvases)
						for (UI::Element& sibling : canvas.items)
						{
							GameObject* node = Scripts::Find(root, sibling.id);
							if (!node || node == o || node->parent != o->parent || !sibling.input)
								continue;
							UI::Rect overlap = visible.Intersect(sibling.box).Intersect(sibling.clip);
							if (overlap.w > 0 && overlap.h > 0 && result.at("overlaps").size() < 32)
								result["overlaps"].push_back(sibling.id);
						}
				}
			}
			return result;
		}
		if (op == "select_node")
		{
			GameObject* o = Object(root, GetField(a, "node"));
			selected = o->uuid;
			return o->uuid;
		}
		Require(!scene.Playing(), "Stop Play before editing the scene.");
		EditorHierarchy& tree = EditorProperties::Instance()->hierarchy;
		if (!prefabRoot)
			tree.Sync(root);
		if (op == "script_field" || op == "script_enabled" || op == "remove_script")
		{
			const std::string id = GetField(a, "instance");
			const ScriptEntry* attachment = nullptr;
			auto check = [&](auto& self, GameObject* node) -> void
			{
				if (ComponentScript* scripts = node->GetComponent<ComponentScript>(SCRIPT))
				{
					std::vector<ScriptEntry>::const_iterator found = std::ranges::find(scripts->entries, id, &ScriptEntry::instanceId);
					if (found != scripts->entries.cend())
					{
						Require(!tree.Locked(node), "Script owner is locked.");
						attachment = &*found;
						return;
					}
				}
				for (GameObject* child : node->children)
				{
					self(self, child);
				}
			};
			if (!tree.locked.empty() || op == "script_field")
				check(check, root);
			if (op == "script_field")
			{
				Require(attachment, "Unknown script instance in this hierarchy.");
				const std::string key = GetField(a, "field");
				if (!a.contains("value") && !a.contains("target") && !a.contains("asset"))
					return Checked(project.ResetField(scene, id, key, prefabRoot));
				const Authoring::Json& field = ScriptField(*attachment, key);
				if (a.contains("target"))
				{
					GameObject* target = Object(root, GetField(a, "target"));
					return Checked(project.SetField(scene, id, key, ScriptTarget(field, target), prefabRoot));
				}
				const Authoring::Json* element = &field;
				while (element->contains("element"))
					element = &element->at("element");
				Json value = a.at(a.contains("asset") ? "asset" : "value");
				if (element->at("kind") == "resource")
					ResolveScriptAssets(field, value);
				else
					Require(!a.contains("asset"), "This script field does not hold a Library asset.");
				return Checked(project.SetField(scene, id, key, std::move(value), prefabRoot));
			}
			using Authoring::Change;
			Change change = op == "remove_script" ? Change::Remove : a.at("enabled").get<bool>() ? Change::Enable : Change::Disable;
			return Checked(project.ChangeScript(scene, id, change, {}, prefabRoot));
		}
		if (op == "new_scene")
		{
			scene.NewScene();
			return "Created";
		}
		if (op == "save_scene" || op == "open_scene")
		{
			std::string path = op == "save_scene" ? a.value("path", scene.CurrentPath()) : GetField(a, "path");
			ScenePath(path, op == "save_scene" ? aiEdit : FolderAccess::AIRead);
			return Checked(project.SceneFile(scene, path, op == "save_scene"));
		}
		if (op == "create_node" || op == "place_ember" || op == "place_prefab" || op == "place_model")
		{
			GameObject* parent = resolvedParent;
			if (!parent)
				parent = a.contains("parent") ? Object(root, GetField(a, "parent")) : root;
			std::unique_ptr<GameObject> child;
			if (op == "place_ember")
			{
				Require(!tree.Locked(parent), "The parent is locked.");
				SceneProperties* props = SceneProperties::Instance();
				GameObject* previous = props->GetSelectedGO();
				GameObject* node = Primitives::PlaceEmber(*scene.app->resources, parent);
				if (previous)
					props->Select(previous, false);
				else
					props->UnselectGO();
				Require(node, "Failed to install the built-in character package.");
				return {{"id", node->uuid}, {"name", node->name}, {"hasTransform", true}};
			}
			if (op == "place_prefab")
			{
				const std::string path = GetField(a, "path");
				Require(ProjectPath(path).extension() == ".prefab", "Choose a .prefab asset.");
				Require(!tree.Locked(parent), "The parent is locked.");
				const std::string id = AssetReference(path, {RESOURCE_TYPE::PREFAB});
				child = PrefabEditor::Instantiate(scene, id, parent->uuid);
			}
			else if (op == "place_model")
			{
				const std::string path = GetField(a, "path");
				ProjectPath(path);
				std::string name = a.value("name", "");
				for (std::pair<const std::string, Resource*>& idEntry : ResourceProperties::Instance()->resources)
				{
					Resource*& resource = idEntry.second;
					ResourceModel* model = dynamic_cast<ResourceModel*>(resource);
					if (model && model->GetAssetsFile() == path)
					{
						child.reset(MeshImporter::ImportFromProject(model));
						break;
					}
				}
				Require(bool(child), "Model is unavailable. Check its asset path and import status.");
				if (!name.empty())
					child->name = name;
			}
			else
			{
				std::string kind = a.value("kind", "spatial");
				if (kind == "ui")
				{
					std::string name = GetField(a, "name");
					std::string folder = ResolveFolder(parent, a);
					GameObject* n = UI::Create(parent, a.value("preset", "UI Node"));
					Require(n != nullptr, "Unknown UI preset.");
					n->name = name;
					if (n->parent == parent)
						EditorHierarchy::Assign(n, folder);
					return {{"id", n->uuid}, {"name", name}, {"hasTransform", n->GetComponent(TRANSFORM) != nullptr}};
				}
				Require(kind == "empty" || kind == "spatial" || kind == "camera" || kind == "mesh" || kind == "light", "Unknown node kind.");
				child = std::make_unique<GameObject>(GetField(a, "name"), kind != "empty");
				if (kind == "camera")
				{
					child->CreateComponent(CAMERA);
					child->CreateComponent(AUDIO_LISTENER);
				}
				if (kind == "light")
					child->CreateComponent(LIGHT);
				if (kind == "mesh")
				{
					ComponentMeshRenderer* renderer = static_cast<ComponentMeshRenderer*>(child->CreateComponent(MESH_RENDERER));
					renderer->AssignMaterial(Primitives::DefaultMaterial());
				}
			}
			std::string folder = ResolveFolder(parent, a);
			Json result = {{"id", child->uuid}, {"name", child->name}, {"hasTransform", child->GetComponent(TRANSFORM) != nullptr}};
			GameObject* node = child.get();
			parent->AddChildren(child.release());
			EditorHierarchy::Assign(node, folder);
			if (!folder.empty())
				result["folder"] = FolderPath(parent, folder);
			return result;
		}
		if (op == "scene_lighting")
		{
			Require(!tree.Locked(root), "The scene root is locked.");
			const float3 ambient = Vector3(a, "ambient", root->ambient);
			Require(ambient.MinElement() >= 0 && ambient.MaxElement() <= 1, "Ambient light needs values from 0 to 1.");
			root->ambient = ambient;
			return {{"ambient", Xyz(ambient)}};
		}
		if (op == "scene_post_processing")
		{
			Require(!tree.Locked(root), "The scene root is locked.");
			const std::string profile =
				a.contains("asset") ? AssetReference(a.at("asset"), {RESOURCE_TYPE::RENDER_PROFILE}) : root->postProcessing;
			CameraAsset* asset = PostProfile::Find(profile);
			Require(!asset || Accessible(asset->GetAssetsFile()), "This post-processing asset is not available to Ember.");
			Json result = {{"projectDefault", profile.empty()}, {"asset", asset ? asset->GetAssetsFile() : ""}};
			if (asset)
				result["settings"] = asset->Settings();
			if (a.contains("asset"))
				root->postProcessing = profile;
			return result;
		}
		if (op == "material" && a.contains("path"))
			return EmberMaterials::Edit(EmberMaterials::FindMaterial(GetField(a, "path")), a);
		GameObject* o = resolvedNode ? resolvedNode : Object(root, GetField(a, "node"));
		Require(o != root || (prefabRoot && op != "reparent_node" && op != "delete_node"), "Keep the hierarchy root in place.");
		Require(!tree.Locked(o), "Node is locked. Ask the user to unlock it.");
		if (op == "delete_node" || op == "reparent_node" || op == "transform" || op == "set_active" || op == "remove_component")
		{
			Require(!tree.Protected(o), "This branch contains locked nodes.");
		}
		if (op == "animation")
		{
			CO_TYPE type = ParseComponent(a);
			Require(type == ANIMATOR || type == DIRECTOR || type == PARTICLE_EMITTER, "Choose Animator, Director or ParticleEmitter.");
			Component* part = o->GetComponent(type);
			Require(part, "Use add_component first.");
			nlohmann::ordered_json original = part->Save();
			const char* field = type == ANIMATOR ? "Animator" : type == DIRECTOR ? "Timeline" : "Burst";
			ComponentAnimator* animator = o->GetComponent<ComponentAnimator>(ANIMATOR);
			if (a.contains("properties"))
			{
				nlohmann::ordered_json next = original;
				nlohmann::json patch = a.at("properties");
				if (type == PARTICLE_EMITTER && patch.contains("material"))
					patch["material"] = AssetReference(patch.at("material"), {RESOURCE_TYPE::MATERIAL});
				if (patch.contains("model"))
					patch["model"] = AssetReference(patch.at("model"), {RESOURCE_TYPE::MODEL});
				if (patch.contains("clips"))
				{
					Require(patch.at("clips").is_array(), "Expected an array.");
					for (Json& clip : patch.at("clips"))
						clip = AssetReference(clip, {RESOURCE_TYPE::ANIMATION_DATA});
				}
				for (const char* key : {"tracks", "events", "states", "transitions", "layers", "constraints", "sources", "motion", "feet"})
				{
					if (!patch.contains(key))
						continue;
					Require(patch.at(key).is_array(), "Expected an array.");
					for (nlohmann::json& row : patch.at(key))
					{
						Require(row.is_object(), "Expected an animation entry.");
						if (row.contains("audio"))
							row["audio"] = AssetReference(row.at("audio"), {RESOURCE_TYPE::AUDIO_CLIP});
						if (row.contains("prefab"))
							row["prefab"] = AssetReference(row.at("prefab"), {RESOURCE_TYPE::PREFAB});
						if (row.contains("model"))
							row["model"] = AssetReference(row.at("model"), {RESOURCE_TYPE::MODEL});
						if (std::string_view(key) == "constraints" && row.contains("targetNode"))
						{
							GameObject* target = Object(root, GetField(row, "targetNode"));
							Require(target && !tree.Locked(target), "Choose an unlocked IK target.");
							row["targetNode"] = target->uuid;
						}
						if (std::string_view(key) == "tracks")
						{
							for (const char* binding : {"target", "source", "destination"})
							{
								if (!row.contains(binding))
									continue;
								GameObject* target = Object(root, GetField(row, binding));
								Require(target && !tree.Locked(target), "Choose an unlocked timeline target.");
								row[binding] = target->uuid;
							}
						}
					}
				}
				next.at(field).update(patch);
				try
				{
					part->Load({next});
					if (type == ANIMATOR)
					{
						animator->Resolve();
						Require(
							animator->rig && (animator->current.empty() || animator->rig->Find(animator->current)), "Unknown model or motion.");
					}
				}
				catch (...)
				{
					part->Load({original});
					throw;
				}
			}
			Json result = {{"properties", part->Save().at(field)}};
			if (type == ANIMATOR)
			{
				animator->Resolve();
				if (animator->rig)
				{
					result["current"] = animator->current;
					result["time"] = animator->time;
					result["parameters"] = animator->parameters;
					result["sampledBones"] = animator->sampledBones;
					for (const Animation::Bone& bone : animator->rig->bones)
						result["bones"].push_back({{"name", bone.name}, {"parent", bone.parent}});
					for (const Animation::Clip& clip : animator->rig->clips)
						result["clips"].push_back({{"name", clip.name}, {"length", clip.length}});
				}
			}
			return result;
		}
		if (op == "audio")
		{
			CO_TYPE type = ParseComponent(a);
			Require(Audio::IsAudio(type), "Choose an audio component.");
			ComponentAudio* part = o->GetComponent<ComponentAudio>(type);
			Require(part, "Use add_component to attach the audio component first.");
			std::string instance = a.value("instance", "");
			Require(type != AUDIO_SOURCE || part->settings.size() == 1 || !instance.empty(), "Specify the source instance ID.");
			nlohmann::ordered_json* entry = part->Find(instance);
			Require(entry, "Unknown audio instance.");
			if (a.contains("properties"))
			{
				nlohmann::json patch = a.at("properties");
				if (patch.contains("clip"))
					patch["clip"] = AssetReference(patch.at("clip"), {RESOURCE_TYPE::AUDIO_CLIP});
				if (patch.contains("playlist"))
					patch["playlist"] = AssetReference(patch.at("playlist"), {RESOURCE_TYPE::AUDIO_PLAYLIST});
				Audio::Patch(*entry, patch);
			}
			return *entry;
		}
		if (op == "ui")
		{
			CO_TYPE type = UI::Type(GetField(a, "component"));
			Require(UI::IsType(type), "Expected a Lightsteam UI component");
			ComponentUI* existing = UI::Part(o, type, true);
			nlohmann::ordered_json fields = existing ? existing->properties : UI::Defaults(type);
			nlohmann::json properties = a.value("properties", Json::object());
			for (const NlohmannUtilities::Item<nlohmann::json>& keyEntry : properties.items())
			{
				const std::string& key = keyEntry.key();
				nlohmann::json& value = keyEntry.value();
				const RESOURCE_TYPE kind = UI::AssetType(type, key);
				if (kind == RESOURCE_TYPE::UNKNOWN || !value.is_string())
					continue;
				if (kind == RESOURCE_TYPE::TEXTURE)
					value = AssetReference(value, {kind, RESOURCE_TYPE::RENDER_TEXTURE});
				else
					value = AssetReference(value, {kind});
			}
			UI::Assign(fields, properties);
			if (fields.value("mode", "") == "World" && !o->GetComponent(TRANSFORM))
				o->CreateComponent(TRANSFORM);
			UI::Styles::Override(*UI::Attach(o, type), properties);
			return fields;
		}
		if (op == "organize_node")
		{
			std::string folder = ResolveFolder(o->parent, a);
			EditorHierarchy::Assign(o, folder);
			return FolderPath(o->parent, folder);
		}
		if (op == "duplicate_node")
		{
			return Checked(project.Duplicate(scene, o->uuid));
		}
		if (op == "delete_node")
		{
			o->parent->RemoveChildren(o);
			delete o;
			return "Deleted";
		}
		if (op == "rename_node")
		{
			o->name = GetField(a, "name");
			return o->uuid;
		}
		if (op == "reparent_node")
		{
			GameObject* parent = resolvedParent ? resolvedParent : Object(root, GetField(a, "parent"));
			for (GameObject* p = parent; p; p = p->parent)
			{
				Require(p != o, "Cannot create a hierarchy cycle.");
			}
			if (o->parent != parent)
			{
				Require(EditorHierarchy::Move({o}, parent, {}, nullptr), "Locked parent or world transform cannot be preserved.");
			}
			return o->uuid;
		}
		if (op == "transform")
		{
			ComponentTransform* t = o->GetComponent<ComponentTransform>(TRANSFORM);
			Require(t,
				"This node has no Transform. For a new pivot or positioned node use create_node kind spatial. "
				"For an existing node, add_component transform only if intended.");
			const float3 pos = Vector3(a, "position", t->position), rot = Vector3(a, "rotation", t->rotation),
						 scale = Vector3(a, "scale", t->localScale);
			t->position = pos;
			t->rotation = rot;
			t->localScale = scale;
			return {{"position", Xyz(pos)}, {"rotation", Xyz(rot)}, {"scale", Xyz(scale)}};
		}
		if (op == "set_active")
		{
			bool enabled = a.at("active").get<bool>();
			if (!a.contains("component"))
				o->active = enabled;
			else
			{
				const CO_TYPE type = ParseComponent(a);
				Require(type != COLLIDERS && type != JOINTS, "Set enabled on one collider or joint with physics.");
				Component* c = o->GetComponent(type);
				Require(c, "Missing component.");
				c->active = enabled;
			}
			return enabled;
		}
		if (op == "add_component")
		{
			const CO_TYPE type = ParseComponent(a);
			if (Audio::IsAudio(type))
			{
				ComponentAudio* part = o->GetComponent<ComponentAudio>(type);
				Require(!part || type == AUDIO_SOURCE, "This component already exists.");
				if (type != MUSIC_PLAYER && !o->GetComponent(TRANSFORM))
					o->CreateComponent(TRANSFORM);
				if (!part)
					part = static_cast<ComponentAudio*>(o->CreateComponent(type));
				else
					part->settings.push_back(Audio::Source());
				if (type == AUDIO_SOURCE)
					return part->settings.back();
				return part->settings;
			}
			if (EmberPhysics::FindType(GetField(a, "component")))
				return EmberPhysics::Add(o, GetField(a, "component"));
			if (UI::IsType(type))
			{
				Require(!o->GetComponent(type), "This component already exists.");
				UI::Attach(o, type);
			}
			else
				Require(o->CreateComponent(type), "This component already exists.");
			return "Added";
		}
		if (op == "remove_component")
		{
			CO_TYPE type = ParseComponent(a);
			if (EmberPhysics::FindType(GetField(a, "component")))
			{
				EmberPhysics::Remove(o, a);
				return "Removed";
			}
			Require(o->GetComponent(type), "Missing component.");
			if (type == AUDIO_SOURCE)
			{
				ComponentAudio* part = o->GetComponent<ComponentAudio>(type);
				std::string id = a.value("instance", "");
				Require((part->settings.size() == 1 || !id.empty()) && part->Find(id), "Choose a valid source instance.");
				if (part->settings.size() > 1)
				{
					std::vector<nlohmann::ordered_json>& rows = part->settings.get_ref<Audio::Json::array_t&>();
					std::erase_if(rows, [&](nlohmann::ordered_json& item)
					{
						return item.at("instanceId") == id;
					});
					return "Removed";
				}
			}
			for (CO_TYPE physics : {RIGIDBODY, CHARACTER_CONTROLLER, COLLIDERS, JOINTS})
			{
				Require(type != TRANSFORM || !o->GetComponent(physics), "Remove the physics components first. They need this transform.");
			}
			o->DeleteComponent(type);
			return "Removed";
		}
		if (op == "physics")
			return EmberPhysics::Edit(o, a);
		if (op == "camera")
		{
			ComponentCamera* c = o->GetComponent<ComponentCamera>(CAMERA);
			Require(c, "Missing camera.");
			nlohmann::json patch = a;
			patch.erase("node");
			bool main = patch.value("main", false);
			patch.erase("main");
			if (patch.contains("skybox"))
				patch["skybox"] = AssetReference(patch.at("skybox"), {RESOURCE_TYPE::SKYBOX});
			if (patch.contains("targetTexture"))
				patch["targetTexture"] = AssetReference(patch.at("targetTexture"), {RESOURCE_TYPE::RENDER_TEXTURE});
			if (main)
				Require(c->ActiveInScene() && patch.value("renderMode", int(c->camera.options.mode)) != 2, "Choose an active screen camera.");
			if (!patch.empty())
				c->ApplySettings(patch);
			if (main)
				c->MakeMain();
			Json result = c->camera.Settings();
			result["main"] = c->isMainCamera;
			return result;
		}
		if (op == "light")
		{
			ComponentLight* light = o->GetComponent<ComponentLight>(LIGHT);
			Require(light, "Add a light component first.");
			LightSettings next = light->settings;
			for (const NlohmannUtilities::Item<const nlohmann::json>& keyEntry : a.items())
			{
				const std::string& key = keyEntry.key();
				const nlohmann::json& value = keyEntry.value();
				if (key != "node")
					next.Set(key, value);
			}
			light->settings = next;
			return next.Save();
		}
		if (op == "attach_script")
			return Checked(project.Attach(scene, o->uuid, GetField(a, "type"), prefabRoot));
		if (op == "material" || op == "bind_asset")
			return EditMaterial(o, step);
		throw std::runtime_error("Unsupported scene operation.");
	}

	struct ProcedureRun
	{
		GameObject* root;
		const std::unordered_map<std::string, size_t>& revisions;
		// Procedures cannot delete nodes. Resolve local references directly, and index
		// existing nodes on demand when a large layout is edited by name or UUID.
		std::map<std::string, GameObject*> references;
		std::unordered_map<std::string, GameObject*> ids, names;
		std::set<GameObject*> touched;
		std::map<GameObject*, float3> positions;
		std::map<std::string, size_t> counts;
		size_t added = 0;

		void Index(GameObject* node)
		{
			Require(ids.emplace(node->uuid, node).second, "A node ID was reused.");
			std::pair<std::unordered_map<std::string, GameObject*>::iterator, bool> itPair = names.emplace(node->name, node);
			std::unordered_map<std::string, GameObject*>::iterator& it = itPair.first;
			bool& unique = itPair.second;
			if (!unique)
				it->second = nullptr;
			for (GameObject* child : node->children)
				Index(child);
		}

		GameObject* Resolve(Json& args, const char* field)
		{
			if (!args.contains(field))
				return nullptr;
			std::string id = GetField(args, field);
			GameObject* object = nullptr;
			if (id.starts_with('$'))
			{
				Require(references.contains(id), "Invalid node reference.");
				object = references.at(id);
			}
			else if (id == root->uuid)
				object = root;
			else
			{
				if (ids.empty())
					Index(root);
				if (std::unordered_map<std::string, GameObject*>::iterator found = ids.find(id); found != ids.end())
					object = found->second;
				else
				{
					Require(names.contains(id), "Unknown node. Use hierarchy to look up its UUID.");
					object = names.at(id);
					Require(object, "Ambiguous node name. Use the UUID from hierarchy.");
				}
			}
			args[field] = object->uuid;
			if (touched.insert(object).second && revisions.contains(object->uuid))
			{
				size_t revision = std::hash<std::string>{}(object->Save().dump());
				Require(revisions.at(object->uuid) == revision, "Node changed while planning. Inspect it again before editing.");
			}
			return object;
		}

		void CheckTree(GameObject* node, int depth, bool created)
		{
			Require(depth <= 128, "Procedure hierarchy exceeds 128 levels.");
			if (created)
			{
				++added;
				Require(added <= 4096, "Procedure exceeds 4096 new nodes including child nodes.");
			}
			for (GameObject* child : node->children)
			{
				CheckTree(child, depth + 1, created);
			}
		}

		void Verify(size_t index, const Ember::Step& step, GameObject* target, GameObject* parent, const Json& result)
		{
			const std::string& op = step.action;
			const nlohmann::json& args = step.args;
			int depth = 0;
			const bool created = op == "create_node" || op == "place_ember" || op == "place_prefab" || op == "place_model" || op == "duplicate_node";
			if (created)
			{
				std::string id = GetField(result, "id");
				if (op == "duplicate_node")
					parent = target->parent;
				GameObject* owner = parent ? parent : root;
				target = owner->children.empty() ? nullptr : owner->children.back();
				// A UI node can be in a Canvas that was added to the scene for it.
				if (args.value("kind", "") == "ui")
					target = Scripts::Find(root, id);
				Require(target && target->uuid == id && !revisions.contains(id) && touched.insert(target).second,
					"New node was not found or its ID was reused.");
				references["$" + std::to_string(index)] = target;
				if (!ids.empty())
					Index(target);
			}
			if (op == "rename_node")
			{
				ids.clear();
				names.clear();
			}
			if (created || op == "reparent_node")
			{
				if (created && args.value("kind", "") == "ui" && target->parent && UI::Part(target->parent, UI_CANVAS) &&
					target->parent->parent == root && !UI::CanvasOf(parent))
					parent = target->parent;
				Require(target->parent == (parent ? parent : root), "Node parent verification failed.");
				for (GameObject* p = target->parent; p; p = p->parent)
				{
					++depth;
				}
				CheckTree(target, depth, created);
			}
			if (args.contains("folder") && (created || op == "organize_node"))
			{
				Require(FolderPath(target->parent, EditorHierarchy::Folder(target)) == args.at("folder"), "Folder verification failed.");
			}
			if (op == "reparent_node" && positions.contains(target))
			{
				positions[target] = target->GetComponent<ComponentTransform>(TRANSFORM)->position;
			}
			if (op == "rename_node" || op == "create_node")
			{
				Require(target->name == GetField(args, "name"), "Node name verification failed.");
			}
			if (op == "transform")
			{
				ComponentTransform* transform = target->GetComponent<ComponentTransform>(TRANSFORM);
				Require(transform && transform->position.Equals(Vector3(args, "position", transform->position)) &&
						transform->rotation.Equals(Vector3(args, "rotation", transform->rotation)) &&
						transform->localScale.Equals(Vector3(args, "scale", transform->localScale)),
					"Transform verification failed.");
				if (args.contains("position"))
					positions[target] = transform->position;
			}
			if (op == "bind_asset")
			{
				ComponentMeshRenderer* mesh = target->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
				const std::string kind = GetField(args, "component");
				const std::string id = ResolveAsset(GetField(args, "asset"), kind);
				if (kind == "mesh")
					Require(mesh->Resource() && mesh->Resource()->GetUUID() == id, "Mesh assignment failed.");
				else
					Require(mesh->MaterialId() == id, "Material assignment failed.");
			}
			if (op == "set_active")
			{
				const bool active = args.contains("component") ? target->GetComponent(ParseComponent(args))->active : target->active;
				Require(active == args.at("active").get<bool>(), "Active state verification failed.");
			}
			if (op == "add_component")
				Require(target->GetComponent(ParseComponent(args)), "Component verification failed.");
			if (op == "physics")
			{
				Json address = {{"component", args.at("component")}};
				if (args.contains("instance"))
					address["instance"] = args.at("instance");
				Require(EmberPhysics::Edit(target, address) == result, "Physics verification failed.");
			}
			if (op == "scene_lighting")
				Require(root->ambient.Equals(Vector3(args, "ambient", root->ambient)), "Ambient verification failed.");
			if (op == "light")
			{
				const ComponentLight* light = target->GetComponent<ComponentLight>(LIGHT);
				Require(light && Json(light->settings.Save()) == result, "Light verification failed.");
			}
			if (op == "camera")
			{
				ComponentCamera* camera = target->GetComponent<ComponentCamera>(CAMERA);
				Json actual = camera->camera.Settings();
				actual["main"] = camera->isMainCamera;
				Require(actual == result, "Camera verification failed.");
			}
			++counts[op];
		}

		Json Summary() const
		{
			Json summary = {{"actions", counts}, {"created", added}, {"nodes", touched.size()}};
			if (!positions.empty())
			{
				float3 low = positions.begin()->second;
				float3 high = low;
				std::set<std::array<float, 3>> unique;
				std::map<GameObject*, std::set<std::array<float, 3>>> siblings;
				size_t overlaps = 0;
				for (const std::pair<GameObject* const, float3>& objectEntry : positions)
				{
					GameObject* const& object = objectEntry.first;
					const float3& position = objectEntry.second;
					ComponentTransform* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
					Require(transform && transform->position.Equals(position), "Final position verification failed.");
					unique.insert({position.x, position.y, position.z});
					if (!siblings[object->parent].insert({position.x, position.y, position.z}).second)
						++overlaps;
					for (int axis = 0; axis < 3; ++axis)
					{
						low[axis] = math::Min(low[axis], position[axis]);
						high[axis] = math::Max(high[axis], position[axis]);
					}
				}
				summary["localPositions"] = {
					{"verified", positions.size()}, {"distinct", unique.size()}, {"min", Xyz(low)}, {"max", Xyz(high)}};
				if (overlaps)
				{
					summary["warning"] = std::to_string(overlaps) +
						" nodes share a sibling's position. Check spacing and conditional assignments if unintended.";
				}
			}
			return summary;
		}
	};
}

// Editor-thread adapter. No command accepts a widget ID, arbitrary file operation or shell command.
struct EmberEditor
{
	ModuleEditor& editor;
	WindowCodeEditor& code;
	WindowLibrary& library;
	WindowConsole& console;
	ModuleScene& scene;
	ModuleResources& resources;
	Authoring::Project& project = Authoring::GetProject();

	WindowCodeEditor::Tab& GetDocument(const std::string& path) const
	{
		const bool hidden = !code.tabs.contains(path);
		WindowCodeEditor::Tab& tab = code.DocumentTab(path);
		if (hidden)
			tab.background = true;
		return tab;
	}

	// A changed buffer is only ours while the exact edit made by this request is still present.
	std::string Draft(const std::string& path) const
	{
		if (std::map<std::string, Authoring::Document>::const_iterator it = project.Buffers().find(path); it != project.Buffers().end())
		{
			return it->second.id + "#" + std::to_string(it->second.revision);
		}
		if (std::map<std::string, WindowCodeEditor::Tab>::iterator it = code.tabs.find(path); it != code.tabs.end())
			return it->second.Text();
		return {};
	}

	std::optional<size_t> Revision(const Ember::Step& step) const
	{
		if (step.action == "publish_scripts")
			return project.Version();
		std::string path = GetField(step.args, "path");
		if (std::map<std::string, Authoring::Document>::const_iterator it = project.Buffers().find(path); it != project.Buffers().end())
			return it->second.revision;
		if (code.tabs.contains(path))
			return std::hash<std::string>{}(Draft(path));
		return std::nullopt;
	}

	void Ownership(Ember::Conversation& chat, Ember::Step& step, const Json* result) const
	{
		Ember::TaskAccess& task = chat.access;
		std::string& op = step.action;
		nlohmann::json& a = step.args;
		auto ours = [&](const std::string& path)
		{
			std::map<std::string, std::string>::iterator it = task.drafts.find(path);
			return it != task.drafts.end() && it->second == Draft(path);
		};
		if (op == "edit_code" || op == "save_code" || op == "create_script")
		{
			std::string path = GetField(a, "path");
			if (result)
			{
				if (op == "save_code" || step.protection == "changes")
					task.drafts.erase(path);
				else
					task.drafts[path] = Draft(path);
				return;
			}
			if (op == "create_script")
				return;
			const std::map<std::string, Authoring::Document>::const_iterator buffer = project.Buffers().find(path);
			const bool script = buffer != project.Buffers().end();
			const bool dirty = script ? buffer->second.Dirty() : code.tabs.contains(path) && code.tabs.at(path).fileDirty;
			if (dirty && (!ours(path) || (script && buffer->second.conflict)))
				step.protection = "changes";
			if (op == "edit_code")
				return;
			if (!script)
				step.rule = Ember::DocumentFile(path) ? "document" : "shader";
			if (Ember::Extension(path) == ".json")
				step.invalidJson = !JsonDocument::Validate(GetDocument(path).Text()).empty();
			return;
		}
		if (op == "create_json" && !result)
		{
			step.invalidJson = !JsonDocument::Validate(a.value("text", JsonDocument::EmptyObject)).empty();
		}
		if (op == "compile" && a.contains("path") && !GetField(a, "path").ends_with(".cs"))
			step.rule = "shader";
		if (op == "publish_scripts" && !result)
		{
			step.reviewDetails.clear();
			for (const std::pair<const std::string, Authoring::Document>& pathEntry : project.Buffers())
			{
				const std::string& path = pathEntry.first;
				const Authoring::Document& doc = pathEntry.second;
				const bool other = doc.Dirty() && (doc.conflict || !ours(path));
				if (other)
					step.protection = "changes";
				step.reviewDetails += path + (other ? " (other unsaved changes)" : doc.Dirty() ? " (task draft)" : "") + "\n";
			}
		}
		if (op == "vault_inspect" && !result)
		{
			const Ember::Profile* profile = editor.ai->Active();
			if (!step.workerName.empty())
			{
				Ember::Worker* worker = chat.worker;
				profile = worker && worker->profile ? &*worker->profile : nullptr;
			}
			Require(profile, "Select an Ember model to inspect Vault content.");
			step.destination = ModelSelection(*profile);
			step.reviewDetails = GetField(a, "source") + "\n" + profile->name + " / " + profile->model;
		}
		if (op == "build" && !result)
		{
			GameBuilder::Settings& settings = editor.projectSettings->settings;
			if (!settings.output.empty())
			{
				step.destination = Projects::Utf8(fs::weakly_canonical(fs::absolute(settings.output)) / settings.game.product);
			}
		}

		if (!(step.needs & (Ember::Access::Hierarchy | Ember::Access::Scene | Ember::Access::Inspector)) ||
			(step.needs & Ember::Access::Game) || op == "window" || op == "hierarchy" || op == "inspect" || op == "select_node" ||
			op == "scene_camera" || op == "screenshot" || op == "show_screenshot" || op == "investigate")
			return;

		nlohmann::ordered_json snapshot = Scripts::Snapshot(scene.Authored());
		std::string stamp = std::to_string(scene.generation) + "\n" + snapshot.dump();
		if (!result && task.scene != stamp)
		{
			// A user or another task touched the scene. Drop cleanup rights conservatively.
			task.objects.clear();
			task.components.clear();
			task.scripts.clear();
			task.ownsSceneChanges = editor.history && editor.history->MatchesSavedScene(scene.generation, snapshot);
		}
		if (result && op == "procedure" && !task.scene.empty())
		{
			const nlohmann::json before = Json::parse(task.scene.substr(task.scene.find('\n') + 1));
			std::set<std::string> existing;
			for (const nlohmann::json& row : before)
			{
				existing.insert(row.at("UUID").get<std::string>());
				for (const nlohmann::json& component : row.at("Components"))
				{
					if (component.contains("UUID"))
						existing.insert(component.at("UUID").get<std::string>());
				}
			}
			for (const nlohmann::ordered_json& row : snapshot)
			{
				const std::string id = row.at("UUID").get<std::string>();
				const bool created = !existing.contains(id);
				if (created)
					task.objects.insert(id);
				for (const nlohmann::ordered_json& component : row.at("Components"))
				{
					if (component.contains("UUID"))
					{
						const std::string key = component.at("UUID").get<std::string>();
						if (!existing.contains(key))
							task.components.insert(key);
					}
					if (created && component.contains("Entries"))
					{
						for (const nlohmann::ordered_json& entry : component.at("Entries"))
						{
							task.scripts.insert(entry.at("instanceId").get<std::string>());
						}
					}
				}
			}
		}
		task.scene = std::move(stamp);
		if (result)
		{
			if (op == "save_scene")
				task.ownsSceneChanges = true;
			if (op == "new_scene" || op == "open_scene")
				task.scene.clear();
			if (op == "create_node" || op == "place_ember" || op == "place_prefab" || op == "place_model" || op == "duplicate_node")
			{
				GameObject* created = Object(scene.Authored(), result->at("id").get<std::string>());
				for (nlohmann::ordered_json& row : Scripts::Snapshot(created))
				{
					task.objects.insert(row.at("UUID").get<std::string>());
					for (nlohmann::ordered_json& c : row.at("Components"))
					{
						if (c.contains("UUID"))
							task.components.insert(c.at("UUID").get<std::string>());
						if (c.contains("Entries"))
						{
							for (nlohmann::ordered_json& entry : c.at("Entries"))
							{
								task.scripts.insert(entry.at("instanceId").get<std::string>());
							}
						}
					}
				}
			}
			if (op == "attach_script")
				task.scripts.insert(result->at("instanceId").get<std::string>());
			if (op == "add_component")
			{
				GameObject* target = Object(scene.Authored(), GetField(a, "node"));
				if (Component* added = target->GetComponent(ParseComponent(a)))
					task.components.insert(added->uuid);
			}
			return;
		}
		if (op == "save_scene")
		{
			std::string path = a.value("path", scene.CurrentPath());
			if (path != scene.CurrentPath() && fs::exists(ScenePath(path, aiEdit)))
				step.protection = "overwrite";
			else if (!task.ownsSceneChanges)
				step.protection = "changes";
		}
		if (op == "delete_node" || op == "remove_component")
		{
			GameObject* target = Object(scene.Authored(), GetField(a, "node"));
			step.destination = target->uuid;
			if (op == "remove_component")
			{
				Component* item = target->GetComponent(ParseComponent(a));
				if (!item || !task.components.contains(item->uuid))
					return;
				// Keep components that other content may depend on under explicit review.
				if (target->GetComponent(SCRIPT) ||
					(item->type == TRANSFORM &&
						(target->HasChildren() || target->GetComponent(CAMERA) || target->GetComponent(MESH_RENDERER) ||
							target->GetComponent(LIGHT))))
					return;
				// Colliders and joints are referenced by their instance, and bodies by their object.
				std::vector<std::string> ids = {item->uuid};
				if (item->type == RIGIDBODY)
					ids.push_back(target->uuid);
				if (a.contains("instance"))
					ids.push_back(GetField(a, "instance"));
				else if (item->type == COLLIDERS || item->type == JOINTS || item->type == AUDIO_SOURCE)
					return;
				for (nlohmann::ordered_json& row : snapshot)
				{
					if (row.at("UUID") == target->uuid)
						continue;
					const std::string text = row.dump();
					if (std::ranges::any_of(ids, [&](std::string& id)
					{
						return text.contains(id);
					}))
						return;
				}
				step.rule = "cleanup";
			}
			else
			{
				// A reparented pre-existing child or an outside reference requires review.
				std::set<std::string> ids;
				for (nlohmann::ordered_json& row : Scripts::Snapshot(target))
				{
					std::string id = row.at("UUID").get<std::string>();
					if (!task.objects.contains(id))
						return;
					ids.insert(id);
					for (nlohmann::ordered_json& c : row.at("Components"))
					{
						if (c.contains("UUID"))
							ids.insert(c.at("UUID").get<std::string>());
						if (c.contains("Entries"))
						{
							for (nlohmann::ordered_json& entry : c.at("Entries"))
							{
								ids.insert(entry.at("instanceId").get<std::string>());
							}
						}
					}
				}
				for (nlohmann::ordered_json& row : snapshot)
				{
					if (ids.contains(row.at("UUID").get<std::string>()))
						continue;
					std::string text = row.dump();
					for (const std::string& id : ids)
					{
						if (text.contains(id))
							return;
					}
				}
				step.rule = "cleanup";
			}
		}
		if (op == "remove_script" && task.scripts.contains(GetField(a, "instance")))
		{
			const std::string instance = GetField(a, "instance");
			for (nlohmann::ordered_json& row : snapshot)
			{
				for (nlohmann::ordered_json& c : row.at("Components"))
				{
					if (!c.contains("Entries"))
						continue;
					const nlohmann::ordered_json& entries = c.at("Entries");
					for (const nlohmann::ordered_json& entry : entries)
					{
						if (entry.at("instanceId") == instance)
						{
							if (entries.size() > 1)
								return;
						}
						else if (entry.dump().contains(instance))
							return;
					}
				}
			}
			step.rule = "cleanup";
		}
	}

	std::string Review(const Ember::Step& step) const
	{
		const std::string& op = step.action;
		if (op == "delete_asset")
		{
			ProjectPath(GetField(step.args, "path"), aiEdit);
			return editor.history->Review(GetField(step.args, "path"));
		}
		if (step.actor && op == "window")
		{
			std::string verb = step.args.at("open").get<bool>() ? "Open " : "Close ";
			if (step.args.value("focus", false))
				verb = "Focus ";
			return verb + GetField(step.args, "window") + "?";
		}
		if (op == "create_json" || op == "save_code")
		{
			const std::string path = GetField(step.args, "path");
			if (Ember::Extension(path) == ".json")
			{
				const unsigned int needed = op == "create_json" ? FolderAccess::AIWrite : aiEdit;
				ProjectPath(path, needed);
				const std::string text = op == "create_json" ? step.args.value("text", JsonDocument::EmptyObject) : GetDocument(path).Text();
				const std::string error = JsonDocument::Validate(text);
				if (!error.empty())
					return "Invalid JSON in " + path + ". " + error + " Save anyway?";
				return op == "create_json" ? "Create this JSON document?" : "Save this JSON document?";
			}
			if (op == "create_json")
				throw std::runtime_error("Use a .json filename.");
			if (Ember::DocumentFile(path))
				return "Save this document?";
			if (!GetField(step.args, "path").ends_with(".cs"))
				return "Save and compile this shader?";
			return "Save the current script, including any unsaved edits?";
		}
		if (op == "edit_code")
		{
			std::string path = GetField(step.args, "path");
			if ((project.Buffers().contains(path) && project.Buffers().at(path).Dirty()) ||
				(code.tabs.contains(path) && code.tabs.at(path).fileDirty))
			{
				return "Replace the unsaved edits in this document?";
			}
		}
		const bool assignsShader =
			(op == "bind_asset" && step.args.value("component", "") == "shader") || (op == "material" && step.args.contains("shader"));
		if (assignsShader)
		{
			if (op == "material" && step.args.value("makeUnique", false))
				return "Load and compile this shader for the new material copy?";
			return "Load and compile this shader for the shared material?";
		}
		if (op == "save_scene")
		{
			const std::string path = step.args.value("path", scene.CurrentPath());
			if (path != scene.CurrentPath() && fs::exists(ScenePath(path, aiEdit)))
			{
				return "Overwrite this existing scene?";
			}
			return "Save the current scene, including your unsaved edits?";
		}
		return {};
	}

	Json ConsoleAction(const Ember::Step& step) const
	{
		const nlohmann::json& a = step.args;
		if (step.action == "clear_logs")
		{
			console.ClearLogs();
			return "Cleared";
		}
		if (step.action == "log_filter")
		{
			ModuleEditor::Perspective& view = editor.perspectives[step.actor];
			view.errors = a.value("error", view.errors);
			view.warnings = a.value("warning", view.warnings);
			view.successes = a.value("success", view.successes);
			view.engine = a.value("engine", view.engine);
			return "Updated";
		}
		Json lines = Json::array();
		std::string search = a.value("search", "");
		int limit = math::Clamp(a.value("limit", 20), 1, 100);
		for (size_t i = console.loggs->Size(); i && int(lines.size()) < limit; --i)
		{
			const ModuleEditor::Perspective& view = editor.perspectives[step.actor];
			const Loggs::Entry& entry = console.loggs->Get(i - 1);
			const LOG_TYPE type = entry.type;
			if ((type == LOG_TYPE::ERRO && !view.errors) || (type == LOG_TYPE::ATTENTION && !view.warnings) ||
				(type == LOG_TYPE::SUCCESS && !view.successes) || (type == LOG_TYPE::ENGINE && !view.engine))
				continue;
			const std::string& text = entry.text;
			if (!text.contains(search))
				continue;
			// Do not export potential secret-bearing log lines.
			if (!Ember::SensitiveText(text))
				lines.push_back({{"type", type}, {"text", text}});
		}
		return lines;
	}

	Json GetSettings(const Ember::Step& step) const
	{
		const nlohmann::json& a = step.args;
		if (step.action == "configuration")
		{
			RenderProperties* render = RenderProperties::Instance();
			Time* time = Time::Instance();
			COLORMODE& theme = editor.eProps->colorMode;
			for (const NlohmannUtilities::Item<const nlohmann::json>& kEntry : a.items())
			{
				const std::string& k = kEntry.key();
				Require(k == "theme" || k == "vsync" || k == "fps", "This setting is not available to Ember.");
			}
			int mode = a.value("theme", int(theme)), fps = a.value("fps", time->frameCap);
			const bool vsync = a.value("vsync", render->vsync);
			Require(mode >= 0 && mode <= 3 && fps >= 1 && fps <= Time::maxFrameCap, "Invalid theme or frame limit.");
			theme = static_cast<COLORMODE>(mode);
			if (render->vsync != vsync)
			{
				render->vsync = vsync;
				render->ToggleVsync();
			}
			if (a.contains("fps"))
			{
				time->frameCap = fps;
				time->capEnabled = true;
			}
			return {{"theme", mode}, {"vsync", vsync}, {"fps", fps}};
		}
		WindowProjectSettings& page = *editor.projectSettings;
		Require(page.loaded, "Project Settings are not loaded.");
		if (!a.empty() || step.action == "build")
		{
			Require(!page.dirty && !page.pendingInput, "Finish the pending Project Settings edit first.");
		}
		if (step.action == "build")
			throw std::runtime_error("Use the background build queue.");
		Json data = page.settings;
		nlohmann::ordered_json mixer = Audio::DefaultMixer();
		mixer.update(page.settings.game.audio);
		data["game"]["audio"] = mixer;
		if (!a.empty())
		{
			for (const NlohmannUtilities::Item<const nlohmann::json>& kEntry : a.items())
			{
				const std::string& k = kEntry.key();
				const nlohmann::json& v = kEntry.value();
				Require(k == "game" || k == "symbols" || k == "include" || k == "disabledScenes", "Unsupported project setting.");
				if (k == "game")
				{
					Require(v.is_object(), "Expected game settings.");
					for (const NlohmannUtilities::Item<const nlohmann::json>& nameEntry : v.items())
					{
						const std::string& name = nameEntry.key();
						Require(name != "gameId" && data.at("game").contains(name), "Unknown game setting.");
					}
					data["game"].update(v, true);
				}
				else
					data[k] = v;
			}
			GameBuilder::Settings next = data.get<GameBuilder::Settings>();
			for (std::string& path : next.game.scenes)
			{
				ScenePath(path);
			}
			for (std::string& path : next.disabledScenes)
			{
				ScenePath(path);
			}
			GameConfig check = next.game;
			if (check.scenes.empty())
				check.scenes.push_back("");
			check.Validate();
			editor.history->CheckSettings();
			GameBuilder::SaveSettings(next);
			page.settings = std::move(next);
			if (page.selectedScene >= int(page.settings.game.scenes.size()))
				page.selectedScene = -1;
		}
		data.erase("icon");
		data.erase("output");
		return data;
	}

	// Engine resources are read from disk without opening an editable tab.
	Json ReadPackage(const std::string& path, const fs::path& file, size_t offset) const
	{
		Require(Ember::DocumentFile(path) || Ember::SourceCode(path), "Expected a script, shader, Markdown, TXT or JSON document.");
		Require(fs::is_regular_file(file), "Unknown package file.");
		const std::string text = GameFiles::Read(file);
		Require(offset <= text.size(), "Offset exceeds document length.");
		return {{"path", path}, {"text", text.substr(offset, 12000)}, {"size", text.size()}, {"readOnly", true}};
	}

	Json CodeAction(const Ember::Step& step) const
	{
		const std::string& op = step.action;
		const nlohmann::json& a = step.args;
		if (op == "code_list")
		{
			FileSystemProperties& fs = *FileSystemProperties::Instance();
			std::string search = a.value("search", "");
			if (!search.empty())
			{
				Json hits = Json::array();
				for (nlohmann::ordered_json& hit : project.Search(search))
				{
					if (fs.CanAIRead(hit.value("path", "")))
					{
						hits.push_back(std::move(hit));
					}
				}
				if (const ShaderAuthoring::Definition* definition = ShaderAuthoring::FindDefinition(search))
				{
					if (fs.CanAIRead(definition->path))
						hits.push_back({{"path", definition->path}, {"line", definition->line}, {"readOnly", true}});
				}
				return hits;
			}
			Json files = Json::array();
			for (const std::pair<const std::string, Authoring::Document>& pathEntry : project.Buffers())
			{
				const std::string& path = pathEntry.first;
				const Authoring::Document& d = pathEntry.second;
				if (fs.CanAIRead(path))
				{
					files.push_back({{"path", path}, {"revision", d.revision}, {"dirty", d.Dirty()}});
				}
			}
			for (ResourceShader* shader : ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
			{
				const std::string& path = shader->GetAssetsFile();
				if (fs.IsAssetPath(path) && fs.CanAIRead(path))
				{
					files.push_back({{"path", path}});
				}
			}
			for (const std::pair<const std::string, Resource*>& idEntry : library.resInstance->resources)
			{
				Resource* const& resource = idEntry.second;
				const std::string& path = resource ? resource->GetAssetsFile() : std::string();
				if (resource && IsEditorDocument(resource->GetType()) && fs.IsAssetPath(path) && fs.CanAIRead(path))
				{
					files.push_back({{"path", path}});
				}
			}
			for (const std::pair<const std::string, std::string>& nameEntry : RenderingPackage::Files())
			{
				const std::string& name = nameEntry.first;
				const std::string path = std::string(RenderingPackage::root) + name;
				if (fs.CanAIRead(path))
					files.push_back({{"path", path}, {"readOnly", true}, {"canCopy", RenderingPackage::CanCopy(path)}});
			}
			return files;
		}
		if (op == "script_fields")
		{
			const std::string type = GetField(a, "type");
			const Authoring::Json& types = project.Types();
			Require(types.contains(type) && Accessible(types.at(type).at("path").get<std::string>()),
				"Choose a compiled behaviour available to Ember.");
			return types.at(type).at("fields");
		}
		if (op == "code_api")
		{
			return Ember::SearchCodeApi(CodeApiTypes(), a.value("search", ""));
		}
		if (op == "diagnostics")
			return project.Status();
		if (op == "compile" && !a.contains("path"))
			throw std::runtime_error("Use the isolated compilation queue.");
		const std::string path = GetField(a, "path");
		const bool writeCode = op == "create_script" || op == "edit_code" || op == "save_code";
		const std::filesystem::path file = ProjectPath(path, writeCode ? aiEdit : FolderAccess::AIRead, op == "read_code");
		if (path.starts_with("Packages/"))
			return ReadPackage(path, file, a.value("offset", size_t{}));
		if (op == "create_script")
		{
			const std::string text = a.value("text", "");
			Require(file.extension() == ".cs", "Expected a C# filename.");
			Checked(project.Create(path));
			project.DeferPublication();
			if (!text.empty())
				Checked(project.Edit(path, project.Buffers().at(path).revision, text));
			Folder(path);
			library.gridDirty = true;
		}
		if (file.extension() == ".cs")
		{
			Require(project.Buffers().contains(path), "Unknown C# document.");
			const Authoring::Document& doc = project.Buffers().at(path);
			if (op == "save_code")
			{
				project.DeferPublication();
				return Checked(project.Save(path, doc.revision, false));
			}
			if (op == "edit_code")
			{
				nlohmann::json result = Checked(project.Edit(path, a.at("revision").get<uint64_t>(), a.at("text").get<std::string>()));
				project.DeferPublication();
				return result;
			}
			if (op == "compile")
				throw std::runtime_error("Use the isolated compilation queue.");
			uint64_t offset = a.value("offset", size_t{});
			Require(offset <= doc.text.size(), "Offset exceeds document length.");
			return {{"path", path}, {"text", doc.text.substr(offset, 12000)}, {"size", doc.text.size()}, {"revision", doc.revision},
				{"dirty", doc.Dirty()}};
		}
		const bool document = Ember::DocumentFile(path) || ShaderInclude(path);
		Require(document || file.extension() == ".shader" || file.extension() == ".lss",
			"Expected a script, shader, Markdown, TXT or JSON document.");
		ResourceShader* shader = nullptr;
		for (ResourceShader* resource : ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
		{
			if (resource->GetAssetsFile() == path)
				shader = resource;
		}
		if (document)
		{
			Require(op != "compile", "Documents are editor-only.");
			Require(fs::is_regular_file(file), "Unknown document.");
			this->GetDocument(path);
		}
		else
			Require(shader, "Unknown shader.");
		std::map<std::string, WindowCodeEditor::Tab>::iterator it = code.tabs.find(path);
		if (it == code.tabs.end())
		{
			std::string source = GameFiles::Read(file);
			WindowCodeEditor::Tab& tab = code.tabs.try_emplace(path, WindowCodeEditor::Tab::Kind::Shader).first->second;
			tab.background = true;
			tab.shaderId = shader->GetUUID();
			tab.editor.SetText(source);
			tab.savedText = tab.Text();
		}
		WindowCodeEditor::Tab& tab = code.tabs.at(path);
		const std::string text = tab.Text();
		const std::string version = std::to_string(std::hash<std::string>{}(text));
		if (op == "edit_code")
		{
			Require(a.at("revision") == version, "Document changed. Read it again.");
			tab.editor.ReplacePreservingView(a.at("text").get<std::string>());
			tab.fileDirty = tab.Text() != tab.savedText;
			if (document && !tab.shaderId.empty())
			{
				std::string issue = editor.app->ui->styles.Edit(tab.shaderId, tab.Text());
				tab.compilationError = !issue.empty();
				return Json{{"edited", true}, {"valid", issue.empty()}, {"error", issue}};
			}
			if (tab.kind == WindowCodeEditor::Tab::Kind::Json)
			{
				tab.ValidateJson();
				return Json{{"edited", true}, {"valid", tab.jsonError.empty()}, {"error", tab.jsonError}};
			}
			return "Edited";
		}
		if (op == "save_code" || op == "compile")
		{
			if (document)
			{
				if (tab.kind == WindowCodeEditor::Tab::Kind::Json)
				{
					tab.ValidateJson();
					if (!tab.jsonError.empty())
					{
						Require(step.state == Ember::Step::Approved && step.approval == Review(step),
							"Saving invalid JSON requires explicit approval.");
					}
				}
				Require(code.Save(path), "Cannot save document. Check the Console.");
				return "Saved";
			}
			TextEditor disk;
			disk.SetText(GameFiles::Read(file));
			Require(disk.GetText() == tab.savedText, "The shader changed on disk. Reload it in Code Editor first.");
			if (op == "save_code")
			{
				Require(code.Save(path), "Could not save shader.");
				if (tab.compilationError)
					throw Ember::CompilerIssue("The shader was saved but did not compile.\n" + shader->Problem());
			}
			else
			{
				Require(!tab.fileDirty, "Save the shader before compiling.");
				if (ShaderManager::ImportToProject(shader))
					throw Ember::CompilerIssue("The shader did not compile.\n" + shader->Problem());
			}
			return "Compiled";
		}
		uint64_t offset = a.value("offset", size_t{});
		Require(offset <= text.size(), "Offset exceeds document length.");
		Json result = {
			{"path", path}, {"text", text.substr(offset, 12000)}, {"size", text.size()}, {"revision", version}, {"dirty", tab.fileDirty}};
		if (tab.kind == WindowCodeEditor::Tab::Kind::Json)
		{
			tab.ValidateJson();
			result["valid"] = tab.jsonError.empty();
			result["error"] = tab.jsonError;
		}
		return result;
	}

	ProjectFolder* Folder(const std::string& path) const
	{
		ProjectFolder* parent = LibraryFiles::FindFolder(path.substr(0, path.find_last_of('/')));
		Require(parent, "Parent folder does not exist.");
		ProjectManager::FolderSystemUpdate(parent);
		return parent;
	}

	void Bind(Ember::Vault& vault) const
	{
		vault.destination = [*this]
		{
			return library.currentFolder->CanUserWrite() ? library.currentFolder->path : std::string("Assets");
		};
		vault.drag = [*this]
		{
			Ember::FileIds paths;
			for (LibraryFiles::Move& move : library.dragged)
			{
				paths.push_back(move.source);
			}
			return paths;
		};
		vault.transfer = [*this](const std::filesystem::path& src, const std::string& target, const Json& meta)
		{
			return Transfer(src, target, meta);
		};
		vault.reveal = [*this](const std::string& path)
		{
			library.NavigateTo(*Folder(path));
			library.enabled = true;
			library.selected.insert(path);
			library.search = Projects::Utf8(Projects::FromUtf8(path).filename());
			ImGui::SetWindowFocus(library.name.c_str());
		};
	}

	std::string Identify(const std::string& path) const
	{
		for (const std::pair<const std::string, Authoring::Document>& fileEntry : project.Buffers())
		{
			const std::string& file = fileEntry.first;
			const Authoring::Document& doc = fileEntry.second;
			if (!_stricmp(path.c_str(), file.c_str()))
				return doc.id;
		}
		for (std::pair<const std::string, Resource*>& idEntry : library.resInstance->resources)
		{
			const std::string& id = idEntry.first;
			Resource*& res = idEntry.second;
			if (res && res->GetType() != RESOURCE_TYPE::MESH && !_stricmp(res->GetAssetsFile().c_str(), path.c_str()))
				return id;
		}
		return {};
	}

	std::string Resolve(const std::string& id) const
	{
		for (const std::pair<const std::string, Authoring::Document>& fileEntry : project.Buffers())
		{
			const std::string& file = fileEntry.first;
			const Authoring::Document& doc = fileEntry.second;
			if (doc.id == id)
				return file;
		}
		std::map<std::string, Resource*>& pool = library.resInstance->resources;
		std::map<std::string, Resource*>::iterator it = pool.find(id);
		return it != pool.end() && it->second ? it->second->GetAssetsFile() : "";
	}

	std::string Transfer(const fs::path& source, const std::string& path, const Json& metadata) const
	{
		Require(!scene.Playing(), "Stop Play before importing.");
		std::filesystem::path dest = ProjectPath(path, FolderAccess::UserRead | FolderAccess::UserWrite);
		std::filesystem::path meta = Projects::FromUtf8(path + ".meta");
		ProjectFolder* parent = Folder(path);
		Require(!parent->ReadOnly() && !parent->GetFile(path) && !fs::exists(dest) && !fs::exists(meta),
			"Choose an unused filename in a writable Library folder.");
		std::string ext = Ember::Extension(path);
		if (Ember::ImageFile(path))
			Ember::LoadPicture(source, 128);
		// Native glTF import validates the model and its buffers. The preview library only reads FBX and Collada here.
		if (Ember::ModelFile(path) && ext != ".glb" && ext != ".gltf")
		{
			Ember::MeshPreview preview(source);
		}
		if (ext == ".material" || ext == ".mat")
		{
			Require(Json::parse(GameFiles::Read(source), nullptr, false).is_object(), "Invalid material.");
		}
		Require(fs::copy_file(source, dest), "Could not copy the Vault file.");
		library.gridDirty = true;
		try
		{
			if (!metadata.empty())
				GameFiles::Write(meta, metadata.dump(4));
			ProjectManager::FolderSystemUpdate(parent);
			if (ext == ".cs")
			{
				Checked(project.Refresh());
				project.DeferPublication();
			}
			else
				resources.FolderFileCheck(parent);
			std::string id = Identify(path);
			Require(!id.empty() && Json::parse(GameFiles::Read(meta)).at("UUID") == id, "Missing Library metadata.");
			const RESOURCE_TYPE type = ModuleResources::GetResourceType(ext.substr(1));
			if (type == RESOURCE_TYPE::MODEL || type == RESOURCE_TYPE::TEXTURE || type == RESOURCE_TYPE::MATERIAL ||
				type == RESOURCE_TYPE::SHADER || type == RESOURCE_TYPE::LIGHTING || type == RESOURCE_TYPE::SKYBOX ||
				type == RESOURCE_TYPE::RENDER_TEXTURE || type == RESOURCE_TYPE::RENDER_PROFILE)
			{
				Resource* item = library.resInstance->resources.at(id);
				std::filesystem::path cache = Projects::FromUtf8(item->GetProjectFile());
				Require(!cache.empty() && fs::is_regular_file(cache) && fs::file_size(cache) > 0,
					"Import failed. Check the Console. The original remains in the Vault.");
				if (Ember::ModelFile(path))
				{
					std::unique_ptr<GameObject> model(MeshImporter::ImportFromProject(static_cast<ResourceModel*>(item)));
					Require(bool(model), "The model did not import correctly.");
				}
				if (Ember::ImageFile(path))
					Ember::LoadPicture(cache, 128);
			}
			return id;
		}
		catch (...)
		{
			std::error_code ec;
			if (ProjectItem* item = parent->GetFile(path))
			{
				if (!item->resUuid.empty())
					library.DeleteResource(item, parent);
				else
				{
					std::erase(parent->projectItem, item);
					delete item;
				}
			}
			fs::remove(dest, ec);
			fs::remove(meta, ec);
			if (ext == ".cs")
				project.Refresh();
			throw;
		}
	}

	std::string PrefabAsset(const std::string& path, unsigned access) const
	{
		Require(ProjectPath(path, access).extension() == ".prefab", "Choose a .prefab asset.");
		return AssetReference(path, {RESOURCE_TYPE::PREFAB});
	}

	Json InspectPrefab(const Ember::Step& step) const
	{
		const std::string path = step.args.value("path", PrefabEditor::CurrentPath());
		Require(!path.empty(), "No prefab is open. Supply an asset path.");
		const std::string id = PrefabAsset(path, FolderAccess::AIRead);
		const Prefabs::Json rows = PrefabEditor::ReadAsset(scene, id);
		Json page = {{"path", path}, {"open", scene.editingPrefab}, {"revision", PrefabEditor::SourceRevision(id, rows)},
			{"nodes", Json::array()}};
		const size_t overhead = page.dump().size() + 32;
		size_t bytes = overhead;
		for (size_t i = step.args.value("offset", size_t{}); i < rows.size(); ++i)
		{
			Json row = rows.at(i);
			if (step.resultBudget)
			{
				size_t size = row.dump().size() + 1;
				if (overhead + size > step.resultBudget)
				{
					row = {{"UUID", row.at("UUID")}, {"Name", row.at("Name")}, {"detailsOmitted", true}};
					for (const Prefabs::Json& component : rows.at(i).at("Components"))
					{
						if (component.at("Type") != SCRIPT)
							continue;
						Json entries = Json::array();
						for (const Prefabs::Json& entry : component.at("Entries"))
						{
							entries.push_back({{"className", entry.at("className")}, {"instanceId", entry.at("instanceId")}});
						}
						row["Components"] = Json::array({{{"Type", SCRIPT}, {"Entries", std::move(entries)}}});
						if (overhead + row.dump().size() + 1 > step.resultBudget)
							row.erase("Components");
						break;
					}
					size = row.dump().size() + 1;
				}
				if (bytes + size > step.resultBudget && !page.at("nodes").empty())
				{
					page["nextOffset"] = i;
					break;
				}
				bytes += size;
			}
			page["nodes"].push_back(std::move(row));
		}
		return page;
	}

	Json EditPrefab(const Ember::Step& step) const
	{
		const std::string path = GetField(step.args, "path");
		const std::string id = PrefabAsset(path, aiEdit);
		Require(!step.operations.empty(), "Expected validated prefab edits.");
		EditorHierarchy& tree = EditorProperties::Instance()->hierarchy;
		tree.Sync(scene.Authored());
		if (scene.editingPrefab)
			Require(!tree.Protected(scene.Authored()), "The open prefab contains locked nodes.");
		else
		{
			std::vector<GameObject*> instances;
			CollectInstances(scene.Authored(), id, instances);
			for (GameObject* instance : instances)
				Require(!tree.Protected(instance), "A linked instance contains locked nodes.");
		}
		PrefabEditor::EditAsset(scene, id, GetField(step.args, "revision"), [&](GameObject& root)
		{
			std::string selected;
			std::shared_ptr<Camera> camera;
			bool validateScripts = false;
			for (const Ember::Step& edit : step.operations)
			{
				Require(!(edit.needs & ~step.needs) && edit.approval.empty() && Review(edit).empty(), "Review this action separately.");
				SceneAction(scene, edit, selected, camera, nullptr, nullptr, &root);
				if (edit.action == "attach_script" || edit.action == "remove_script" || edit.action == "delete_node" ||
					edit.action == "remove_component")
					validateScripts = true;
			}
			if (validateScripts)
				Checked(project.Validate(Scripts::Snapshot(&root)));
		});
		Observe(step.actor);
		library.gridDirty = true;
		return Json{{"path", path}, {"saved", !scene.editingPrefab}, {"edits", step.operations.size()}};
	}

	Json Assets(const Ember::Step& step) const
	{
		const nlohmann::json& a = step.args;
		const std::string& op = step.action;
		if (op == "assets")
		{
			std::string term = a.value("search", "");
			FileSystemProperties& fs = *FileSystemProperties::Instance();
			Json entries = Json::array();
			for (nlohmann::ordered_json& asset : project.Assets())
			{
				if (asset.at("type") == RESOURCE_TYPE::MESH)
				{
					const ResourceMesh* mesh = library.resInstance->Find<ResourceMesh>(asset.at("id").get_ref<const std::string&>().c_str());
					if (mesh)
						asset["path"] = LibraryPath(*mesh);
				}
				const std::string path = asset.at("path").get<std::string>();
				if (!fs.CanAIRead(path) || !path.contains(term))
				{
					continue;
				}
				entries.push_back(asset);
			}
			auto folders = [&](auto& self, ProjectFolder* dir) -> void
			{
				if (!dir->CanAIRead())
				{
					return;
				}
				if (dir->path.contains(term))
					entries.push_back({{"folder", dir->path}});
				for (ProjectFolder* child : dir->children)
				{
					self(self, child);
				}
			};
			for (ProjectFolder* root : library.fsInstance->AssetRoots())
			{
				folders(folders, root);
			}
			return entries;
		}
		Require(!scene.Playing(), "Stop Play before changing project assets.");
		std::string path = GetField(a, "path");
		const bool modify = op == "apply_prefab" || op == "move_asset" || op == "delete_asset" || op == "texture" || op == "camera_asset";
		std::filesystem::path file = ProjectPath(path, modify ? aiEdit : FolderAccess::AIWrite);
		ProjectFolder* parent = Folder(path);
		auto cameraProperties = [&]()
		{
			nlohmann::json properties = a.value("properties", Json::object());
			for (const char* key : {"panorama", "front", "back", "left", "right", "top", "bottom", "primaryProbe", "secondaryProbe"})
				if (properties.contains(key))
					properties[key] = AssetReference(properties.at(key), {RESOURCE_TYPE::TEXTURE});
			if (properties.contains("generator"))
			{
				std::string id = AssetReference(properties.at("generator"), {RESOURCE_TYPE::SHADER});
				CameraAsset::ValidateGenerator(id);
				properties["generator"] = id;
			}
			if (properties.contains("effects") && properties.at("effects").contains("ColorLookup"))
			{
				Json& lookup = properties.at("effects").at("ColorLookup");
				if (lookup.contains("texture"))
					lookup["texture"] = AssetReference(lookup.at("texture"), {RESOURCE_TYPE::TEXTURE});
			}
			if (properties.contains("materials"))
			{
				for (Json& entry : properties.at("materials"))
					entry["material"] = AssetReference(entry.at("material"), {RESOURCE_TYPE::MATERIAL});
			}
			return properties;
		};
		if (op == "camera_asset")
		{
			CameraAsset* asset = library.resInstance->Find<CameraAsset>(Identify(path).c_str());
			Require(asset, "Select a Skybox, Render Texture or Post-Processing Profile.");
			if (a.contains("properties"))
			{
				nlohmann::ordered_json data = asset->Settings();
				const CameraAsset::Json changes = cameraProperties();
				// An effect keeps the settings that are not named. Null removes it.
				if (asset->GetType() == RESOURCE_TYPE::RENDER_PROFILE)
					data.merge_patch(changes);
				else
					data.update(changes);
				asset->Store(data);
			}
			return asset->Settings();
		}
		if (op == "texture")
		{
			ResourceTexture* texture = library.resInstance->Find<ResourceTexture>(Identify(path).c_str());
			Require(texture, "Select an imported texture.");
			constexpr const char* modes[] = {"Repeat", "Clamp", "Mirror"};
			auto wrap = [&](const char* field, TextureWrap current)
			{
				if (!a.contains(field))
					return current;
				const std::string value = a.at(field).get<std::string>();
				const char* const* const mode = std::ranges::find(modes, value);
				Require(mode != std::end(modes), "Choose Repeat, Clamp or Mirror for texture wrapping.");
				return TextureWrap(mode - std::begin(modes));
			};
			const TextureWrap wrapU = wrap("wrapU", texture->sampling.wrapU);
			const TextureWrap wrapV = wrap("wrapV", texture->sampling.wrapV);
			const bool anisotropic = a.value("anisotropic", texture->sampling.anisotropic);
			if (a.contains("environment"))
				texture->SetEnvironment(a.at("environment").get<bool>());
			if (a.contains("normalMap") || a.contains("alphaCutoff"))
				texture->SetMipFilter(a.value("normalMap", texture->normalMap), a.value("alphaCutoff", texture->alphaCutoff));
			if (a.contains("linear"))
				texture->SetLinear(a.at("linear").get<bool>());
			if (a.contains("nearest") || a.contains("mipmaps"))
				texture->SetSampling(a.value("nearest", texture->nearest), a.value("mipmaps", texture->mipmaps));
			if (a.contains("compressed"))
				texture->SetCompressed(a.at("compressed").get<bool>());
			TextureSampling sampling = texture->sampling;
			sampling.wrapU = wrapU;
			sampling.wrapV = wrapV;
			sampling.anisotropic = anisotropic;
			texture->SetSampler(sampling);
			return {{"path", path}, {"linear", texture->linear}, {"nearest", texture->nearest}, {"compressed", texture->compressed},
				{"wrapU", modes[int(texture->sampling.wrapU)]}, {"wrapV", modes[int(texture->sampling.wrapV)]},
				{"anisotropic", texture->sampling.anisotropic}, {"normalMap", texture->normalMap}, {"alphaCutoff", texture->alphaCutoff},
				{"mipmaps", texture->mipmaps}, {"environment", texture->environment}};
		}
		if (op == "move_asset" || op == "delete_asset")
		{
			ProjectItem* item = parent->GetFile(path);
			Require(item && fs::is_regular_file(file), "Select an existing asset file.");
			if (op == "move_asset")
			{
				std::string dest = GetField(a, "to");
				std::filesystem::path target = ProjectPath(dest, FolderAccess::AIWrite);
				std::string error = library.ApplyMoves({{parent, path, Folder(dest), Projects::Utf8(target.filename())}}, true);
				if (!error.empty())
					throw std::runtime_error(error);
				return dest;
			}
			if (step.actor)
			{
				Require(step.state == Ember::Step::Approved && step.approval == editor.history->Review(path),
					"Review changed references before deleting.");
			}
			editor.history->Delete(path);
			return "Moved to Pending Deletions";
		}
		if (op == "create_prefab" || op == "apply_prefab")
		{
			Require(file.extension() == ".prefab", "Choose a .prefab filename.");
			GameObject* node = Object(scene.Authored(), GetField(a, "node"));
			EditorHierarchy& tree = EditorProperties::Instance()->hierarchy;
			tree.Sync(scene.Authored());
			Require(!tree.Protected(node), "This branch contains locked nodes.");
			if (op == "apply_prefab")
			{
				Require(!scene.editingPrefab, "Finish prefab editing before applying a scene instance.");
				const std::string id = AssetReference(path, {RESOURCE_TYPE::PREFAB});
				Require(node->prefab.contains("Asset") && node->prefab.at("Asset") == id,
					"Select the linked root instance of the requested prefab.");
				std::vector<GameObject*> instances;
				CollectInstances(scene.Authored(), id, instances);
				for (GameObject* instance : instances)
				{
					Require(!tree.Protected(instance), "A linked instance contains locked nodes.");
				}
				const std::string root = node->uuid;
				PrefabEditor::ApplyAsset(scene, root);
			}
			else
			{
				PrefabEditor::CreateAsset(scene, node->uuid, parent->path, Projects::Utf8(file.stem()));
			}
			library.gridDirty = true;
			Observe(step.actor);
			return Json{{"path", path}, {"id", Identify(path)}};
		}
		Require(!fs::exists(file) && !fs::exists(Projects::FromUtf8(path + ".meta")), "Choose an unused path.");
		if (op == "create_folder")
			Require(fs::create_directory(file), "Could not create folder.");
		else if (op == "import_asset")
		{
			const std::filesystem::path source = ImportSource(a, file);
			if (step.importStage.empty())
				Require(fs::copy_file(source, file), "Could not copy asset.");
			else
			{
				Require(MoveFileW(Projects::FromUtf8(step.importStage).c_str(), file.c_str()) != 0,
					"Import destination changed or could not be published.");
			}
		}
		else if (op == "create_json")
		{
			Require(Ember::Extension(path) == ".json", "Use a .json filename.");
			const std::string text = a.value("text", JsonDocument::EmptyObject);
			Require(step.state == Ember::Step::Approved && step.approval == Review(step), "Creating a JSON document requires approval.");
			GameFiles::Write(file, text);
		}
		else if (op == "create_markdown" || op == "create_text")
		{
			const std::string ext = Ember::Extension(path);
			if (op == "create_text")
			{
				Require(ext == ".txt" || ext == ".lssui" || ext == ".uitheme", "Use a .txt, .lssui or .uitheme filename.");
				if (ext != ".txt")
					UI::Parse(a.value("text", ""));
			}
			else
				Require(ext == ".md" || ext == ".markdown", "Use a .md or .markdown filename.");
			GameFiles::Write(file, a.value("text", ""));
		}
		else if (op == "create_playlist")
		{
			Require(file.extension() == ".playlist", "Use a .playlist filename.");
			nlohmann::ordered_json data = Audio::Playlist();
			data.update(Audio::Json(a.value("properties", Json::object())));
			for (nlohmann::ordered_json& track : data.at("tracks"))
				track["clip"] = AssetReference(track.at("clip"), {RESOURCE_TYPE::AUDIO_CLIP});
			Audio::ValidatePlaylist(data);
			GameFiles::Write(file, data.dump(4));
		}
		else if (op == "create_render_profile")
		{
			Require(file.extension() == ".renderprofile", "Use a .renderprofile filename.");
			const CameraAsset::Json data = CameraAsset::Validate(RESOURCE_TYPE::RENDER_PROFILE, cameraProperties());
			CameraAsset::CheckProfile(data);
			GameFiles::Write(file, data.dump(4));
		}
		else if (op == "create_skybox" || op == "create_render_texture")
		{
			bool sky = op == "create_skybox";
			Require(file.extension() == (sky ? ".skybox" : ".rendertexture"), "Use the matching camera asset extension.");
			nlohmann::ordered_json data =
				CameraAsset::Validate(sky ? RESOURCE_TYPE::SKYBOX : RESOURCE_TYPE::RENDER_TEXTURE, cameraProperties());
			GameFiles::Write(file, data.dump(4));
		}
		else if (op == "create_shader")
		{
			const std::filesystem::path extension = file.extension();
			Require(extension == ".shader" || extension == ".hlsl" || extension == ".hlsli", "Use .shader, .hlsl or .hlsli.");
			Require(file.filename() != "Lightsteam.hlsl", "Lightsteam.hlsl is reserved for the engine shader library.");
			Require(!a.contains("package") || !a.contains("text"), "Choose a package source or supply shader text.");
			if (a.contains("package"))
			{
				const std::string source = GetField(a, "package");
				Require(source.starts_with(RenderingPackage::root) && RenderingPackage::CanCopy(source) &&
						ProjectPath(source, FolderAccess::AIRead, true).extension() == extension,
					"Choose a matching material shader, template or helper in Packages/Rendering.");
				GameFiles::Write(file, RenderingPackage::CopySource(source, Projects::Utf8(file.stem())));
			}
			else if (extension == ".shader" && !a.contains("text"))
				GameFiles::Write(file, RenderingPackage::CopySource("Templates/Surface.shader", Projects::Utf8(file.stem())));
			else
				GameFiles::Write(file, a.value("text", ""));
		}
		else
		{
			Require(op == "create_material" && file.extension() == ".material", "Use a .material filename.");
			GameFiles::Write(file, EmberMaterials::Create(Projects::Utf8(file.stem()), a));
		}
		ProjectManager::FolderSystemUpdate(parent);
		// Import now, so that the next step can use the new asset.
		if ((op == "import_asset" && !Ember::ModelFile(path)) || Ember::DocumentFile(path) ||
			op == "create_shader" || op == "create_material" || op == "create_skybox" ||
			op == "create_render_texture" || op == "create_render_profile" || op == "create_playlist")
			resources.FolderFileCheck(parent);
		else
			library.resInstance->requestFullFolderFileCheck = true;
		library.gridDirty = true;
		return path;
	}

	std::vector<std::string> WorkerResources(const Ember::Step& step) const
	{
		std::vector<std::string> keys;
		const std::string& op = step.action;
		const nlohmann::json& args = step.args;
		if (op == "configuration" || op == "project_settings" || op == "scene_lighting" || op == "scene_post_processing")
			keys.push_back(op);
		if (op == "place_ember")
			keys.push_back("Assets/Ember");
		if (op == "material" && args.contains("path"))
			keys.push_back(EmberMaterials::FindMaterial(GetField(args, "path")).GetAssetsFile());
		if (op == "create_prefab" || op == "apply_prefab" || op == "edit_prefab" || op == "delete_node" ||
			op == "reparent_node" || op == "new_scene" || op == "open_scene")
		{
			GameObject* root = args.contains("node") ? Object(scene.Authored(), GetField(args, "node")) : scene.Authored();
			auto visit = [&](auto& self, GameObject* node) -> void
			{
				if (!node)
					return;
				keys.push_back(node->uuid);
				for (GameObject* child : node->children)
					self(self, child);
			};
			if (op == "apply_prefab" || (op == "edit_prefab" && !scene.editingPrefab))
			{
				std::vector<GameObject*> instances;
				CollectInstances(scene.Authored(), AssetReference(args.at("path"), {RESOURCE_TYPE::PREFAB}), instances);
				for (GameObject* instance : instances)
				{
					visit(visit, instance);
				}
			}
			else
			{
				visit(visit, root);
			}
			return keys;
		}
		if (args.contains("node"))
		{
			std::string target = GetField(args, "node");
			if (target.starts_with('$'))
				return keys; // Created locally by this procedure.
			GameObject* node = Object(scene.Authored(), target);
			std::string component = args.value("component", op);
			if (op == "attach_script")
				component = "scripts";
			if (op == "material" || (op == "bind_asset" && component == "shader"))
			{
				ComponentMeshRenderer* mesh = node->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
				if (mesh && !mesh->MaterialId().empty())
					keys.push_back(EmberMaterials::FindMaterial(mesh->MaterialId()).GetAssetsFile());
			}
			if (component == "shader")
				component = "material";
			if (op == "organize_node" || op == "rename_node" || (op == "set_active" && !args.contains("component")))
				component = "hierarchy";
			keys.push_back(node->uuid + "/" + component);
		}
		else if (args.contains("instance"))
		{
			std::string instance = GetField(args, "instance");
			for (const nlohmann::ordered_json& row : Scripts::Snapshot(scene.Authored()))
			{
				for (const nlohmann::ordered_json& component : row.at("Components"))
				{
					if (!component.contains("Entries"))
						continue;
					for (const nlohmann::ordered_json& entry : component.at("Entries"))
					{
						if (entry.at("instanceId") == instance)
							keys.push_back(row.at("UUID").get<std::string>() + "/scripts/" + instance);
					}
				}
			}
		}
		return keys;
	}

	void Observe(int actor) const
	{
		std::unordered_map<std::string, uint64_t>& revisions = editor.perspectives[actor].objects;
		revisions.clear();
		auto visit = [&](auto& self, GameObject* node) -> void
		{
			if (!node)
				return;
			nlohmann::ordered_json data = node->Save();
			revisions[node->uuid] = std::hash<std::string>{}(data.dump());
			for (nlohmann::ordered_json& component : data["Components"])
			{
				if (component.contains("Entries"))
				{
					for (nlohmann::ordered_json& entry : component.at("Entries"))
					{
						revisions[entry.at("instanceId").get<std::string>()] = std::hash<std::string>{}(entry.dump());
					}
				}
			}
			for (GameObject* child : node->children)
			{
				self(self, child);
			}
		};
		visit(visit, scene.Authored());
	}

	bool Prepare(Ember::Step& step) const
	{
		using namespace Ember;
		std::string& op = step.action;
		if (step.started && op != "import_asset")
			return true;
		if (scene.editingPrefab && op != "edit_prefab" && !step.IsObservation())
			throw EditorIssue("A prefab is open. Use inspect_prefab and edit_prefab, or return to the scene first.");
		if (op == "inspect_prefab")
			return true;
		if (op == "edit_prefab")
		{
			if (scene.editingPrefab && (ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0)))
			{
				step.waitingFor = "Waiting for you to finish editing the prefab.";
				return false;
			}
			step.waitingFor.clear();
			return true;
		}
		if (op == "publish_scripts" || op == "compile" || op == "play" || op == "build")
		{
			uint64_t revision = project.Version();
			if (op == "compile" && step.args.contains("path"))
			{
				std::string path = GetField(step.args, "path");
				ProjectPath(path);
				if (path.ends_with(".cs"))
					Require(project.Buffers().contains(path), "Unknown script.");
			}
			if (op == "play")
				revision ^= std::hash<std::string>{}(Scripts::Snapshot(scene.Authored()).dump());
			if (op == "build")
				revision ^= std::hash<std::string>{}(Json(editor.projectSettings->settings).dump());
			if (!step.observed)
				step.observed = revision;
			Require(*step.observed == revision, "Inputs changed after the request. Reassess and ask for approval again.");
		}
		const bool replace = op == "open_scene" || op == "new_scene";
		const bool whole = replace || op == "save_scene";
		const bool change = !(step.needs & Access::Game) && (step.needs & (Access::Hierarchy | Access::Inspector | Access::Scene)) &&
			op != "inspect" && op != "hierarchy" && op != "select_node" && op != "scene_camera" && op != "screenshot" &&
			op != "show_screenshot" && op != "window";
		const bool file = op == "save_code" || op == "edit_code" || op == "move_asset" || op == "delete_asset";
		auto wait = [&](const char* reason)
		{
			step.waitingFor = reason;
			return false;
		};
		step.waitingFor.clear();
		if (scene.Playing() &&
			(change || op == "publish_scripts" || op == "build" || op == "move_asset" || op == "delete_asset" || op.starts_with("create_") ||
				op == "import_asset" || op == "import_from_vault" || op == "vault_import"))
		{
			return wait("Waiting for you to finish Play.");
		}
		if (editor.history->Detached())
		{
			Require(!replace && (op != "save_scene" || step.args.value("path", scene.CurrentPath()) == scene.CurrentPath()),
				"Save the background scene at its original path.");
		}
		ImGuiContext* ctx = ImGui::GetCurrentContext();
		auto active = [&](const char* title)
		{
			return ctx->ActiveId && ctx->ActiveIdWindow && ctx->ActiveIdWindow->RootWindow == ImGui::FindWindowByName(title);
		};
		bool editing = false;
		size_t stamp = 0;
		if (op == "animation_editor" && (editor.animation->AuthorBusy() || (ctx->ActiveIdWindow && ctx->ActiveId &&
			std::string_view(ctx->ActiveIdWindow->Name).contains("##Animation"))))
			return wait("Waiting for you to finish editing the animation.");
		if (op == "vault_inspect" || op == "vault_import")
		{
			std::string source = GetField(step.args, "source");
			WindowVault& panel = *editor.vaultWindow;
			if (panel.catalog.Busy() && panel.catalog.Data().files.empty())
				return wait("Indexing the shared Vault.");
			const AssetVault::Index& index = panel.catalog.Data();
			Require(index.files.contains(source) || (op == "vault_inspect" && index.CanInspect(source)), "Select an asset from vault_search.");
			if (op == "vault_inspect")
			{
				constexpr std::string_view categories[] = {
					"Models", "Animations", "Images", "Textures", "Sprites", "Materials", "Audio", "Videos", "Fonts", "Prefabs"};
				std::map<std::string, AssetVault::Asset>::const_iterator file = index.files.find(source);
				step.vaultAsset = file != index.files.end() && std::ranges::contains(categories, file->second.category);
			}
			std::string version = AssetVault::Version(panel.catalog.Path(source));
			stamp = std::hash<std::string>{}(version);
			if (!step.observed)
				step.observed = stamp;
			Require(*step.observed == stamp, "Vault file changed. Search again.");
		}
		else if (op == "import_asset")
		{
			std::string path = GetField(step.args, "path");
			const std::filesystem::path target = ProjectPath(path, FolderAccess::AIWrite);
			const std::filesystem::path source = ImportSource(step.args, target);
			Require(!fs::exists(target), "Choose an unused path.");
			stamp = size_t(fs::last_write_time(source).time_since_epoch().count()) ^ fs::file_size(source);
			if (!step.observed)
				step.observed = stamp;
			Require(*step.observed == stamp, "Source changed. Check the asset again before importing it.");
		}
		else if (file)
		{
			const std::string path = GetField(step.args, "path");
			std::filesystem::path disk = ProjectPath(path, aiEdit);
			if (project.Buffers().contains(path))
				stamp = project.Buffers().at(path).revision;
			else if (code.tabs.contains(path))
				stamp = std::hash<std::string>{}(code.tabs.at(path).Text());
			else if (fs::is_regular_file(disk))
				stamp = fs::file_size(disk);
			if (fs::exists(disk))
				stamp ^= size_t(fs::last_write_time(disk).time_since_epoch().count());
			editing = code.activePath == path &&
				((ctx->ActiveId && code.Owns(ctx->ActiveIdWindow)) ||
					(code.Owns(ctx->NavWindow) && (ctx->IO.WantTextInput || !ctx->IO.InputQueueCharacters.empty() || ImGui::IsMouseDown(0))));
			if (op == "delete_asset" || op == "move_asset")
			{
				editing |= active("Library") || library.rename.open || library.box.Active() || !library.dragged.empty() ||
					library.newFileData.openPopup || library.nextFolder || library.pasteFolder;
			}
		}
		else if (change)
		{
			GameObject* target = step.args.contains("node") ? Object(scene.Authored(), GetField(step.args, "node")) : nullptr;
			GameObject* selected = SceneProperties::Instance()->GetSelectedGO();
			WindowInspector* inspector = dynamic_cast<WindowInspector*>(editor.PanelByTitle("Inspector"));
			const bool wholeBranch = op == "delete_node" || op == "create_prefab" || op == "apply_prefab";
			editing = !editor.history->Detached() &&
				(!target || target == selected || (inspector && inspector->Inspects(target->uuid)) || wholeBranch) &&
				(active("Inspector") || active("Hierarchy") || Gizmos::CapturesMouse());
			if (target)
			{
				stamp = std::hash<std::string>{}(target->Save().dump());
				const std::unordered_map<std::string, uint64_t>& prior = editor.perspectives[step.actor].objects;
				if (!editing && prior.contains(target->uuid))
				{
					Require(prior.at(target->uuid) == stamp, "Node changed while planning. Inspect it again and preserve the user's edits.");
				}
			}
			if (step.args.contains("instance"))
			{
				std::string id = GetField(step.args, "instance");
				bool found = false;
				for (nlohmann::ordered_json& row : Scripts::Snapshot(scene.Authored()))
				{
					for (nlohmann::ordered_json& component : row["Components"])
					{
						if (!component.contains("Entries"))
							continue;
						for (nlohmann::ordered_json& entry : component.at("Entries"))
						{
							if (entry.at("instanceId") == id)
							{
								stamp = std::hash<std::string>{}(entry.dump());
								const std::unordered_map<std::string, uint64_t>& prior = editor.perspectives[step.actor].objects;
								if (!editing && prior.contains(id))
								{
									Require(prior.at(id) == stamp, "Script fields changed. Inspect the latest values before editing.");
								}
								found = true;
							}
						}
					}
				}
				Require(found, "Script instance was removed.");
			}
			else if (whole || !target || wholeBranch)
			{
				stamp = std::hash<std::string>{}(Scripts::Snapshot(target ? target : scene.Authored()).dump());
				if (whole && op != "new_scene")
				{
					const std::string path = step.args.value("path", scene.Path(true));
					if (!path.empty())
					{
						std::filesystem::path disk = ScenePath(path, aiEdit);
						stamp ^= std::hash<std::string>{}(path);
						if (fs::exists(disk))
							stamp ^= size_t(fs::last_write_time(disk).time_since_epoch().count());
					}
				}
			}
		}
		else if (op == "configuration" && !step.args.empty() && active("Configuration"))
			return wait("Waiting for Configuration.");
		else if ((op == "project_settings" && !step.args.empty()) || op == "build")
		{
			const WindowProjectSettings& page = *editor.projectSettings;
			if (active("Project Settings") || page.dirty || page.pendingInput)
				return wait("Waiting for Project Settings.");
		}
		if (op == "delete_asset" && !editing)
		{
			std::string review = editor.history->Review(GetField(step.args, "path"));
			if (step.state == Step::Approved)
				Require(step.approval == review, "References changed. Review deletion again.");
			else
				step.approval = review;
		}
		if (change || file)
		{
			if (!step.observed)
				step.observed = stamp;
			if (editing)
				return wait("Waiting for you to finish editing.");
			Require(*step.observed == stamp, "The target changed. Read the latest state, preserve the user's work and ask about conflicts.");
		}
		if (ctx->IO.Framerate > 0 && ctx->IO.Framerate < 28 && (change || file || op == "import_asset") && (ctx->FrameCount % 3))
			return wait("Giving the editor time to render.");
		return true;
	}

	Json RunProcedure(const Ember::Step& step) const
	{
		Require(!scene.Playing() && !scene.editingPrefab, "Finish Play or prefab editing first.");
		Require(!step.operations.empty(), "Expected a validated procedure.");
		ModuleEditor::Perspective& view = editor.perspectives[step.actor];
		ProcedureRun run{scene.Authored(), view.objects};
		const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		size_t index = 0;
		try
		{
			for (const Ember::Step& operation : step.operations)
			{
				Require(std::chrono::steady_clock::now() - start < std::chrono::seconds(2),
					"Procedure time limit reached. Split it into smaller groups.");
				Ember::Step command = operation;
				command.actor = step.actor;
				Require(!(command.needs & ~step.needs) && command.approval.empty() && Review(command).empty(),
					"Use a separate editor action for commands requiring approval.");
				if (command.action == "scene_lighting")
					command.args["node"] = scene.Authored()->uuid;
				GameObject* target = run.Resolve(command.args, "node");
				if (command.args.contains("folder") && !command.args.contains("parent"))
				{
					command.args["parent"] = target && target->parent ? target->parent->uuid : scene.Authored()->uuid;
				}
				GameObject* parent = run.Resolve(command.args, "parent");
				if (command.args.value("connected", "world") != "world")
					run.Resolve(command.args, "connected");
				nlohmann::json result = SceneAction(scene, command, view.selected, view.camera, target, parent);
				run.Verify(index, command, target, parent, result);
				++index;
			}
			nlohmann::json summary = run.Summary();
			Observe(step.actor);
			return summary;
		}
		catch (const std::exception& e)
		{
			editor.history->RollbackProcedure();
			const char* const message =
				dynamic_cast<const Ember::EditorIssue*>(&e) ? e.what() : "Invalid command arguments or scene operation.";
			throw Ember::EditorIssue(
				"Procedure rolled back at action " + std::to_string(math::Min(index + 1, step.operations.size())) + ". " + message);
		}
	}

	// Replaces the project paths of a draft with asset references.
	void ResolveMotion(Animation::Json& steps) const
	{
		for (Animation::Json& change : steps)
		{
			if (change.at("op") == "event")
			{
				if (change.contains("audio"))
					change["audio"] = AssetReference(change.at("audio"), {RESOURCE_TYPE::AUDIO_CLIP});
				if (change.contains("prefab"))
					change["prefab"] = AssetReference(change.at("prefab"), {RESOURCE_TYPE::PREFAB});
			}
			if (change.at("op") == "combine" && change.contains("file"))
			{
				const std::string file = change.at("file");
				Require(ProjectPath(file, FolderAccess::AIRead, true).extension() == ".lsanim", "Choose a .lsanim reference.");
				change["file"] = AssetReference(file, {RESOURCE_TYPE::ANIMATION_DATA});
			}
		}
	}

	Json AnimationAction(const Ember::Step& step) const
	{
		Require(!scene.Playing() && !scene.editingPrefab && !editor.history->Detached(), "Return to the active scene to edit clips.");
		const nlohmann::json& args = step.args;
		const std::string path = GetField(args, "path");
		const std::string operation = args.value("op", "inspect");
		const bool save = operation == "save";
		const bool shared = args.value("shared", false);
		ProjectPath(path, shared ? aiEdit : FolderAccess::AIRead, !shared);
		const std::string asset = AssetReference(path, {RESOURCE_TYPE::MODEL, RESOURCE_TYPE::ANIMATION_DATA});
		Animation::Json request = args;
		if (args.contains("to"))
		{
			const std::filesystem::path destination = ProjectPath(GetField(args, "to"), aiEdit);
			Require(destination.extension() == ".lsanim" && !fs::exists(destination), "Choose a new .lsanim file.");
		}
		if (args.contains("node"))
		{
			GameObject* object = Object(scene.Authored(), GetField(args, "node"));
			Require(object && !EditorProperties::Instance()->hierarchy.Locked(object), "Choose an unlocked character.");
			ComponentAnimator* animator = object->GetComponent<ComponentAnimator>(ANIMATOR);
			Require(animator, "Choose an Animator.");
			request["node"] = object->uuid;
			const std::string model = animator->settings.value("model", "");
			if (!model.empty())
				ProjectPath(Resolve(model), FolderAccess::AIRead, true);
		}
		if (save && shared)
			Require(step.state == Ember::Step::Approved, "Review editing the shared original first.");
		if (operation == "draft")
			ResolveMotion(request.at("steps"));
		Json result = editor.animation->Author(asset, request, step.actor);
		if (operation == "inspect")
		{
			const std::string file = "Animation-" + request.value("node", asset) + ".md";
			const std::string guidance = "Assets/" + file;
			if (LibraryFiles::ValidName(file) && Accessible(guidance))
			{
				result["guidancePath"] = guidance;
				result["guidanceAvailable"] = fs::is_regular_file(ProjectPath(guidance));
			}
		}
		if (operation == "inspect" || !editor.animation->enabled)
			editor.OpenPanel(*editor.animation);
		if (save && request.contains("node"))
			Observe(step.actor);
		return result;
	}

	Json Execute(const Ember::Step& step) const
	{
		const std::string& op = step.action;
		const nlohmann::json& args = step.args;
		if (op == "animation_editor")
			return AnimationAction(step);
		if (op == "inspect_prefab")
			return InspectPrefab(step);
		if (op == "edit_prefab")
			return EditPrefab(step);
		if (op == "window")
		{
			Require(step.userWindow, "Only a user request can change a window.");
			Window* w = editor.PanelByTitle(GetField(args, "window"));
			Require(w, "Unknown window.");
			const bool open = args.at("open").get<bool>();
			if (w->name == "Scene Editor" || w->name == "Game")
			{
				Require(open, "The active viewport cannot be closed.");
				Require(w->name == "Scene Editor" || scene.Playing(), "Start Play to use Game.");
				editor.OpenPanel(*w);
				return "Focused";
			}
			if (w == &code && !open)
				Require(!code.Dirty(), "Save or discard unsaved code before closing.");
			if (w == &code && open && args.contains("path"))
			{
				const std::string wanted = GetField(args, "path");
				std::string path;
				for (const nlohmann::json& item : CodeAction({"code_list", Json::object(), Ember::Access::Code}))
				{
					const std::string candidate = GetField(item, "path");
					if (candidate != wanted && Projects::Utf8(Projects::FromUtf8(candidate).filename()) != wanted)
						continue;
					Require(path.empty() || path == candidate, "Use a unique Assets path to open that file.");
					path = candidate;
				}
				Require(!path.empty(), "Cannot find that file in the project.");
				if (path.ends_with(".cs"))
					code.OpenScript(path);
				else if (Ember::DocumentFile(path) || ShaderInclude(path) || path.starts_with(RenderingPackage::root))
					code.OpenDocument(path);
				else
					code.OpenShader(Identify(path));
			}
			const bool focus = open && (args.value("focus", false) || args.contains("path"));
			if (w == &code && open)
			{
				editor.OpenPanel(code);
				return focus ? "Focused" : "Opened";
			}
			if (open && !w->enabled)
				w->keepFocus = !focus;
			w->enabled = open;
			if (open)
				ImGui::SetWindowCollapsed(w->name.c_str(), false);
			if (focus)
			{
				w->keepFocus = false;
				ImGui::SetWindowFocus(w->name.c_str());
				return "Focused";
			}
			return open ? "Opened" : "Closed";
		}
		if (op == "procedure")
			return RunProcedure(step);
		if (op == "about")
		{
			return {{"engine", "Lightsteam Engine"}, {"major", ENGINE_VERSION_MAJOR}, {"minor", ENGINE_VERSION_MINOR},
				{"patch", ENGINE_VERSION_PATCH}, {"imgui", ImGui::GetVersion()}, {"vulkan", Graphics::ApiVersion()}};
		}
		if (op == "configuration" || op == "project_settings" || op == "build")
			return GetSettings(step);
		if (op == "shaders")
			return EmberMaterials::DescribeShader(args);
		if (step.needs == Ember::Access::Console)
			return ConsoleAction(step);
		if (op.starts_with("vault_"))
		{
			if (op == "vault_import")
				ProjectPath(GetField(args, "path"), FolderAccess::AIWrite);
			return editor.vaultWindow->Execute(step);
		}
		if (op == "assets" || op == "create_prefab" || op == "apply_prefab" || op == "move_asset" || op == "delete_asset" || op == "import_asset" ||
			op == "create_folder" || op == "create_json" || op == "create_text" || op == "create_markdown" || op == "create_shader" ||
			op == "create_material" || op == "create_skybox" || op == "create_render_texture" || op == "create_render_profile" ||
			op == "camera_asset" || op == "create_playlist" || op == "texture")
			return Assets(step);
		if (step.needs == Ember::Access::Code || op == "create_script")
			return CodeAction(step);
		ModuleEditor::Perspective& view = editor.perspectives[step.actor];
		if (op == "open_scene" || op == "new_scene")
		{
			Require(!editor.history->Detached(), "Finish the background scene before replacing it.");
			nlohmann::json result = SceneAction(scene, step, view.selected, view.camera);
			editor.perspectives.clear();
			return result;
		}
		nlohmann::json result = SceneAction(scene, step, view.selected, view.camera);
		if (step.args.contains("instance") || op == "rename_node" || step.args.contains("folder"))
			Observe(step.actor);
		else if (step.args.contains("node") && op != "delete_node")
		{
			GameObject* node = Object(scene.Authored(), GetField(step.args, "node"));
			view.objects[node->uuid] = std::hash<std::string>{}(node->Save().dump());
		}
		return result;
	}
};

void ModuleEditor::ConnectEmber()
{
	EmberEditor bridge{*this, *eProps->codeEditor, *static_cast<WindowLibrary*>(PanelByTitle("Library")),
		*static_cast<WindowConsole*>(PanelByTitle("Console")), *app->scene, *app->resources};
	Ember::Vault& vault = ember->Vault();
	vault.resolve = [bridge](const std::string& id)
	{
		return bridge.Resolve(id);
	};
	vault.identify = [bridge](const std::string& path)
	{
		return bridge.Identify(path);
	};
	bridge.Bind(vault);
	ember->Connect({[bridge](const Ember::Step& step)
	{
		return bridge.Execute(step);
	},
		[bridge](const Ember::Step& step)
	{
		return bridge.Review(step);
	}, [bridge](const Ember::Step& step)
	{
		return !bridge.project.Busy() || (step.action != "attach_script" && step.action != "diagnostics" && step.action != "edit_prefab" &&
			step.action != "script_fields" && step.action != "script_field");
	}});
	Ember::Executor& api = ember->chatSession.editor;
	api.inspectVault = [this](Ember::Request& request, const Ember::Profile& profile, const std::string& file, const std::string& version)
	{
		vaultWindow->Inspect(request, profile, file, version);
	};
	api.codeApi = [bridge]
	{
		return Ember::ApiSnapshot{CodeApiTypes(), bridge.project.Version()};
	};
	api.revision = [bridge](const Ember::Step& step)
	{
		return bridge.Revision(step);
	};
	api.ownership = [bridge](Ember::Conversation& chat, Ember::Step& step, const Json* result)
	{
		bridge.Ownership(chat, step, result);
	};
	api.record = [this](const Ember::Conversation& chat, const Ember::Step& step, bool begin)
	{
		history->Task(chat, step, begin);
	};
	api.selection = []() -> std::string
	{
		GameObject* selected = SceneProperties::Instance()->GetSelectedGO();
		return selected ? selected->uuid : "";
	};
	api.resources = [bridge](const Ember::Step& step)
	{
		return bridge.WorkerResources(step);
	};
	api.snapshot = [bridge](int actor)
	{
		bridge.Observe(actor);
	};
	api.prepare = [bridge](int, Ember::Step& step)
	{
		return bridge.Prepare(step);
	};
	api.scene = [this]
	{
		return std::pair{app->scene->generation, app->scene->Path(true)};
	};
	api.authoredScene = [this]
	{
		return Scripts::Snapshot(app->scene->Authored()).dump();
	};
	ConnectCapture(api);
	ConnectBackground(api);
}
