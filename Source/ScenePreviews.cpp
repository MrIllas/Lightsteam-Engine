#include "ScenePreviews.h"
#include "AssetVault.h"
#include "Camera.h"
#include "ComponentTransform.h"
#include "EmberMedia.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "GameTime.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "Prefabs.h"
#include "ProjectCatalog.h"
#include "Renderer.h"
#include "ResourceMesh.h"
#include "SceneFormat.h"
#include "ScriptRuntime.h"
#include "imgui.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace
{
	namespace fs = std::filesystem;
	using Json = nlohmann::ordered_json;
	constexpr int width = 384;
	constexpr int height = 216;

	// Do not instantiate camera, script, physics or audio components. They can
	// register with the open scene even when their owner is a temporary object.
	std::unique_ptr<GameObject> Load(const fs::path& file, bool project, Camera& camera)
	{
		nlohmann::ordered_json data = Json::parse(GameFiles::Read(file));
		nlohmann::ordered_json& objects = data.at("GameObjects");
		if (project)
			Prefabs::Refresh(objects, false);
		SceneFormat::Validate(data, true);
		std::string selected;
		for (nlohmann::ordered_json& node : objects)
		{
			std::vector<nlohmann::ordered_json>& parts = node.at("Components").get_ref<Json::array_t&>();
			for (const nlohmann::ordered_json& part : parts)
			{
				if (part.at("Type") == MESH_RENDERER && part.value("Active", true))
				{
					const std::string id = part.value("Mesh Uuid", "");
					if (!id.empty() && !ResourceProperties::Instance()->Find<ResourceMesh>(id.c_str()))
						throw std::runtime_error("Missing scene mesh");
				}
				if (part.at("Type") == CAMERA && part.value("Main_camera", false) && part.value("Active", true))
				{
					selected = node.at("UUID").get<std::string>();
					camera.Configure(part.value("Camera", Json::object()));
				}
			}
			std::erase_if(parts, [](const Json& part)
			{
				int type = part.at("Type");
				return type != TRANSFORM && type != LIGHT && type != REFLECTION_PROBE && type != MESH_RENDERER && type != ANIMATOR;
			});
		}
		if (selected.empty() || camera.options.mode == CameraOptions::Mode::Texture)
			throw std::runtime_error("No active main camera");
		std::unique_ptr<GameObject> root = SceneFormat::Instantiate(objects, false);
		GameObject* owner = Scripts::Find(root.get(), selected);
		ComponentTransform* transform = owner ? owner->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
		if (!transform)
			throw std::runtime_error("Missing main camera transform");
		for (GameObject* parent = owner; parent; parent = parent->parent)
			if (!parent->active)
				throw std::runtime_error("Inactive main camera");
		camera.SyncTransform(*transform);
		camera.options.rect = float4(0, 0, 1, 1);
		return root;
	}

	Graphics::Handle Render(const fs::path& path, bool project)
	{
		GameTime::PreviewTime still(0);
		Camera camera;
		std::unique_ptr<GameObject> root = Load(path, project, camera);
		RenderScene scene;
		Renderer::Collect(root.get(), scene);
		if (!root->lighting.empty() && !scene.lighting)
			throw std::runtime_error("Missing scene lighting");
		if (!root->postProcessing.empty() && !scene.effects)
			throw std::runtime_error("Missing scene post-processing");
		unsigned int target = Graphics::CreateTarget(width, height);
		try
		{
			Graphics::BeginTarget(target);
			try
			{
				Renderer::DrawStack({&camera}, width, height, scene);
			}
			catch (...)
			{
				Graphics::EndTarget();
				throw;
			}
			Graphics::EndTarget();
			return target;
		}
		catch (...)
		{
			Graphics::Destroy(target);
			throw;
		}
	}
}

ScenePreviews::~ScenePreviews()
{
	Clear();
}

void ScenePreviews::Clear()
{
	for (std::pair<const std::string, ScenePreviews::Entry>& keyEntry : entries)
	{
		ScenePreviews::Entry& entry = keyEntry.second;
		Graphics::Destroy(entry.image.handle);
	}
	entries.clear();
	Graphics::Destroy(pending.target);
	pending = {};
}

void ScenePreviews::Request(Entry& entry, const std::string& version)
{
	Graphics::Destroy(entry.image.handle);
	entry.image = {};
	entry.requested = true;
	entry.version = version;
	entry.resources = Resource::Changes();
}

ScenePreviews::Image ScenePreviews::Project(const std::string& path, bool saved)
{
	try
	{
		ScenePreviews::Entry& entry = entries[path];
		entry.lastUse = frame;
		const double now = ImGui::GetCurrentContext() ? ImGui::GetTime() : 0;
		if (saved || entry.path.empty() || now >= entry.nextCheck)
		{
			entry.nextCheck = now + .5;
			entry.path = path;
			const std::string version = AssetVault::Version(Projects::FromUtf8(path));
			if (saved || version != entry.version || entry.resources != Resource::Changes())
				Request(entry, version);
		}
		return entry.image;
	}
	catch (const std::exception&)
	{
		return {};
	}
}

ScenePreviews::Image ScenePreviews::Vault(const fs::path& root, const std::string& path, const std::string& version)
{
	ScenePreviews::Entry& entry = entries[Ember::Utf8(root) + "/" + path];
	entry.lastUse = frame;
	if (entry.version != version || (!entry.image.handle && entry.resources != Resource::Changes()))
	{
		entry.path = path;
		entry.root = root;
		Request(entry, version);
	}
	return entry.image;
}

void ScenePreviews::Record()
{
	++frame;
	std::erase_if(entries, [&](std::pair<const std::string, ScenePreviews::Entry>& item)
	{
		Entry& entry = item.second;
		if (entry.requested || pending.key == item.first || entry.lastUse + 1 >= frame)
			return false;
		if (entry.root.empty() && entry.lastUse + 120 >= frame && entries.size() <= 32)
			return false;
		Graphics::Destroy(entry.image.handle);
		return true;
	});
	if (pending.target || !Graphics::Recording() || !GameTime::IsStopped())
		return;
	// Issue at most one thumbnail render per frame, outside the user's camera stack.
	for (std::pair<const std::string, ScenePreviews::Entry>& keyEntry : entries)
	{
		const std::string& key = keyEntry.first;
		ScenePreviews::Entry& entry = keyEntry.second;
		if (!entry.requested)
			continue;
		entry.requested = false;
		try
		{
			const bool project = entry.root.empty();
			if (project && !FileSystemProperties::Instance()->CanUserRead(entry.path))
				continue;
			std::filesystem::path path = project ? Projects::FromUtf8(entry.path) : AssetVault::CheckedPath(entry.root, entry.path);
			if (AssetVault::Version(path) != entry.version)
				continue;
			if (!project)
			{
				std::filesystem::path cache = AssetVault::Thumbnail(entry.root, entry.path, entry.version);
				if (fs::exists(cache))
				{
					try
					{
						Ember::Picture picture = Ember::LoadPicture(cache, width);
						unsigned int handle = Graphics::CreateTexture(picture.width, picture.height, picture.rgba.data());
						entry.image = {handle, picture.width, picture.height};
						break;
					}
					catch (const std::exception&)
					{
					}
				}
			}
			Graphics::Handle target = Render(path, project);
			entry.resources = Resource::Changes();
			if (project)
				entry.image = {target, width, height, true};
			else
				pending = {target, entry.root, key, entry.path, entry.version};
		}
		catch (const std::exception&)
		{
			// A missing main camera or an unresolved dependency keeps the scene icon.
			entry.resources = Resource::Changes();
		}
		break;
	}
}

void ScenePreviews::Finish()
{
	if (!pending.target || Graphics::Recording())
		return;
	ScenePreviews::Capture job = std::exchange(pending, Capture{});
	std::map<std::string, ScenePreviews::Entry>::iterator found = entries.find(job.key);
	try
	{
		if (found != entries.end() && found->second.version == job.version &&
			AssetVault::Version(AssetVault::CheckedPath(job.root, job.path)) == job.version)
		{
			Ember::Picture picture;
			picture.rgba = Graphics::CaptureCamera(job.target, picture.width, picture.height);
			ScenePreviews::Entry& entry = found->second;
			entry.image = {Graphics::CreateTexture(picture.width, picture.height, picture.rgba.data()), picture.width, picture.height};
			GameFiles::Replace(AssetVault::Thumbnail(job.root, job.path, job.version), picture.Png());
		}
	}
	catch (const std::exception&)
	{
	}
	Graphics::Destroy(job.target);
}
