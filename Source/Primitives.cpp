#include "Primitives.h"
#include "ComponentColliders.h"
#include "ComponentMeshRenderer.h"
#include "GameConfig.h"
#include "GameObject.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ProjectFolder.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "ComponentCharacterController.h"
#include "ComponentAnimator.h"
#include "ComponentScript.h"
#include "Authoring.h"
#include "Material.h"
#include "GameTime.h"
#include "LSUUID.h"
#include "MeshImporter.h"
#include <memory>
#include <stdexcept>

std::string Primitives::DefaultMaterial()
{
	const auto meta = std::string(folder) + "/" + material + ".meta";
	if (!std::filesystem::exists(meta)) return {};
	return nlohmann::json::parse(GameFiles::Read(meta)).at("UUID");
}

GameObject* Primitives::PlaceEmber(ModuleResources& resources, GameObject* parent)
try
{
	if (!parent || !GameTime::IsStopped()) return nullptr;
	namespace fs = std::filesystem;
	const fs::path package = "Packages/Ember";
	auto source = GameFiles::Binaries() / "Resources/Ember";
	fs::create_directories(package);
	for (auto file : {"Ember.fbx", "Ember_Diffuse.png", "EmberController.cs", "Ember.animator"})
	{
		if (!fs::exists(package / file)) fs::copy_file(source / file, package / file);
	}
	auto* packages = FileSystemProperties::Instance()->packagesFolder;
	ProjectManager::FolderSystemUpdate(packages, true);
	ProjectFolder* folder = nullptr;
	for (auto* child : packages->children)
	{
		if (child->path == package.generic_string()) folder = child;
	}
	if (!folder) throw std::runtime_error("Missing Ember package");
	resources.RefreshPackage(folder);
	auto id = [&](const char* name)
	{
		auto* file = folder->GetFile((package / name).generic_string());
		if (!file || file->resUuid.empty()) throw std::runtime_error(std::string("Missing Ember asset ") + name);
		return file->resUuid;
	};
	if (!fs::exists(package / "Ember.material"))
	{
		// The Ember atlas already includes the painted lighting and occlusion.
		Material material("Ember", Shader::unlit);
		material.Set("albedo", TextureReference{id("Ember_Diffuse.png")});
		GameFiles::Write(package / "Ember.material", material.Save().dump(2));
		resources.RefreshPackage(folder);
	}
	auto* model = ResourceProperties::Instance()->Find<ResourceModel>(id("Ember.fbx").c_str());
	if (!model) throw std::runtime_error("Missing Ember model");
	auto object = std::unique_ptr<GameObject>(MeshImporter::ImportFromProject(model));
	if (!object) throw std::runtime_error("Cannot instantiate Ember");
	auto* animator = object->GetComponent<ComponentAnimator>(ANIMATOR);
	if (!animator) throw std::runtime_error("Ember has no animation rig");
	animator->settings.update(Animation::Json::parse(GameFiles::Read(package / "Ember.animator")));
	animator->settings["controller"] = id("Ember.animator");
	animator->Reset();
	for (auto* renderer : object->GetComponentsInChildrens<ComponentMeshRenderer>(MESH_RENDERER))
		renderer->AssignMaterial(id("Ember.material"));
	auto* controller = static_cast<ComponentCharacterController*>(object->CreateComponent(CHARACTER_CONTROLLER));
	controller->settings.height = 1.f;
	controller->settings.radius = .32f;
	controller->settings.center = {0, .5f, 0};
	controller->settings.stepOffset = .14f;
	auto& project = Authoring::GetProject();
	auto refreshed = project.Refresh();
	if (!refreshed.ok) throw std::runtime_error(refreshed.Message());
	auto& document = project.Buffers().at("Packages/Ember/EmberController.cs");
	auto* scripts = static_cast<ComponentScript*>(object->CreateComponent(SCRIPT));
	scripts->entries.push_back({LS_UUID::Generate(), document.id, "Lightsteam.Characters.EmberController"});
	if (!project.Types().contains(scripts->entries.back().className)) project.Compile();
	parent->AddChildren(object.get());
	SceneProperties::Instance()->Select(object.get(), false);
	return object.release();
}
catch (const std::exception& error)
{
	LOG(LOG_TYPE::ERRO, "Cannot create Ember: %s", error.what());
	return nullptr;
}

GameObject* Primitives::Place(const Shape& shape, GameObject* parent)
{
	auto* packages = FileSystemProperties::Instance()->packagesFolder;
	auto* pool = ResourceProperties::Instance();
	ResourceModel* model = nullptr;
	ResourceMaterial* surface = nullptr;
	for (auto* package : packages->children)
	{
		if (package->path != folder) continue;
		if (auto* item = package->GetFile(package->path + "/" + shape.file))
		{
			model = pool->Find<ResourceModel>(item->resUuid.c_str());
		}
		if (auto* item = package->GetFile(package->path + "/" + material))
		{
			surface = pool->Find<ResourceMaterial>(item->resUuid.c_str());
		}
		break;
	}
	try
	{
		if (!model || model->meshes.size() != 1 || !surface)
		{
			throw std::runtime_error("Missing primitive mesh or default material in Packages/Primitives.");
		}

		auto object = std::make_unique<GameObject>(shape.name);
		auto* renderer = static_cast<ComponentMeshRenderer*>(object->CreateComponent(MESH_RENDERER));
		renderer->AssignMesh(model->meshes.front()->GetUUID());
		ComponentColliders::AddPrimitive(object.get(), shape.name);
		renderer->AssignMaterial(surface->GetUUID());
		if (!renderer->GetSharedMaterial()) throw std::runtime_error("Cannot load the default material.");

		parent->AddChildren(object.get());
		SceneProperties::Instance()->UnselectGO();
		object->selected = true;
		return object.release();
	}
	catch (const std::exception& error)
	{
		LOG(LOG_TYPE::ERRO, "Cannot create %s: %s", shape.name, error.what());
		return nullptr;
	}
}
