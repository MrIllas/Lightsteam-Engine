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
	const std::string meta = std::string(folder) + "/" + material + ".meta";
	if (!std::filesystem::exists(meta))
		return {};
	return nlohmann::json::parse(GameFiles::Read(meta)).at("UUID");
}

namespace
{
	const std::filesystem::path emberPackage = "Packages/Ember";

	std::string EmberAsset(ProjectFolder& folder, const char* name)
	{
		ProjectItem* file = folder.GetFile((emberPackage / name).generic_string());
		if (!file || file->resUuid.empty())
			throw std::runtime_error(std::string("Missing Ember asset ") + name);
		return file->resUuid;
	}

	ProjectFolder& InstallEmber(ModuleResources& resources)
	{
		namespace fs = std::filesystem;
		const std::filesystem::path source = GameFiles::Binaries() / "Resources/Ember";
		fs::create_directories(emberPackage);
		for (const char* file : {"Ember.fbx", "Ember_Diffuse.png", "EmberController.cs", "Ember.animator"})
		{
			if (!fs::exists(emberPackage / file))
				fs::copy_file(source / file, emberPackage / file);
		}
		ProjectFolder* packages = FileSystemProperties::Instance()->packagesFolder;
		ProjectManager::FolderSystemUpdate(packages, true);
		ProjectFolder* folder = nullptr;
		for (ProjectFolder* child : packages->children)
		{
			if (child->path == emberPackage.generic_string())
				folder = child;
		}
		if (!folder)
			throw std::runtime_error("Missing Ember package");
		resources.RefreshPackage(folder);
		if (!fs::exists(emberPackage / "Ember.material"))
		{
			// The Ember atlas already includes the painted lighting and occlusion.
			Material material("Ember", Shader::unlit);
			material.Set("albedo", TextureReference{EmberAsset(*folder, "Ember_Diffuse.png")});
			GameFiles::Write(emberPackage / "Ember.material", material.Save().dump(2));
			resources.RefreshPackage(folder);
		}
		return *folder;
	}

	std::unique_ptr<GameObject> CreateEmber(ProjectFolder& folder)
	{
		ResourceModel* model = ResourceProperties::Instance()->Find<ResourceModel>(EmberAsset(folder, "Ember.fbx").c_str());
		if (!model)
			throw std::runtime_error("Missing Ember model");
		std::unique_ptr<GameObject> object = std::unique_ptr<GameObject>(MeshImporter::ImportFromProject(model));
		if (!object)
			throw std::runtime_error("Cannot instantiate Ember");
		ComponentAnimator* animator = object->GetComponent<ComponentAnimator>(ANIMATOR);
		if (!animator)
			throw std::runtime_error("Ember has no animation rig");
		animator->settings.update(Animation::Json::parse(GameFiles::Read(emberPackage / "Ember.animator")));
		animator->settings["controller"] = EmberAsset(folder, "Ember.animator");
		animator->Reset();
		for (ComponentMeshRenderer* renderer : object->GetComponentsInChildrens<ComponentMeshRenderer>(MESH_RENDERER))
		{
			renderer->AssignMaterial(EmberAsset(folder, "Ember.material"));
		}
		ComponentCharacterController* controller = static_cast<ComponentCharacterController*>(object->CreateComponent(CHARACTER_CONTROLLER));
		controller->settings.height = 1.f;
		controller->settings.radius = .32f;
		controller->settings.center = {0, .5f, 0};
		controller->settings.stepOffset = .14f;
		return object;
	}

	void AttachEmberController(GameObject& object)
	{
		Authoring::Project& project = Authoring::GetProject();
		Authoring::Result refreshed = project.Refresh();
		if (!refreshed.ok)
			throw std::runtime_error(refreshed.Message());
		const Authoring::Document& document = project.Buffers().at(Authoring::emberController);
		ComponentScript* scripts = static_cast<ComponentScript*>(object.CreateComponent(SCRIPT));
		scripts->entries.push_back({LS_UUID::Generate(), document.id, "Lightsteam.Characters.EmberController"});
		if (!project.Types().contains(scripts->entries.back().className))
			project.Compile();
	}
}

GameObject* Primitives::PlaceEmber(ModuleResources& resources, GameObject* parent)
{
	if (!parent || !GameTime::IsStopped())
		return nullptr;
	try
	{
		std::unique_ptr<GameObject> object = CreateEmber(InstallEmber(resources));
		AttachEmberController(*object);
		parent->AddChildren(object.get());
		SceneProperties::Instance()->Select(object.get(), false);
		return object.release();
	}
	catch (const std::exception& error)
	{
		LOG(LOG_TYPE::ERRO, "Cannot create Ember: %s", error.what());
		return nullptr;
	}
}

GameObject* Primitives::Place(const Shape& shape, GameObject* parent)
{
	ProjectFolder* packages = FileSystemProperties::Instance()->packagesFolder;
	ResourceProperties* pool = ResourceProperties::Instance();
	ResourceModel* model = nullptr;
	ResourceMaterial* surface = nullptr;
	for (ProjectFolder* package : packages->children)
	{
		if (package->path != folder)
			continue;
		if (ProjectItem* item = package->GetFile(package->path + "/" + shape.file))
		{
			model = pool->Find<ResourceModel>(item->resUuid.c_str());
		}
		if (ProjectItem* item = package->GetFile(package->path + "/" + material))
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

		std::unique_ptr<GameObject> object = std::make_unique<GameObject>(shape.name);
		ComponentMeshRenderer* renderer = static_cast<ComponentMeshRenderer*>(object->CreateComponent(MESH_RENDERER));
		renderer->AssignMesh(model->meshes.front()->GetUUID());
		ComponentColliders::AddPrimitive(object.get(), shape.name);
		renderer->AssignMaterial(surface->GetUUID());
		if (!renderer->GetSharedMaterial())
			throw std::runtime_error("Cannot load the default material.");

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
