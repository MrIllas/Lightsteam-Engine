#include "Primitives.h"
#include "PhysicsQueries.h"
#include "ComponentMaterial.h"
#include "ComponentMeshRenderer.h"
#include "GameObject.h"
#include "ModuleFileSystem.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ProjectFolder.h"
#include "ResourceMaterial.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include <memory>
#include <stdexcept>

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
		PhysicsQueries::Primitive(object.get(), shape.name);
		auto* component = static_cast<ComponentMaterial*>(object->CreateComponent(MATERIAL));
		if (surface->GetMaterial()) surface->SetMaterialToComponent(component);
		else surface->ImportFromProject(component);
		if (!component->material) throw std::runtime_error("Cannot load the default material.");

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
