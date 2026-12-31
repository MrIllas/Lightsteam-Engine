#include "ResourceModel.h"
#include "Animation.h"
#include "GameConfig.h"
#include "ModuleResources.h"
#include "ResourceMesh.h"

std::shared_ptr<const Animation::Rig> ResourceModel::AnimationRig()
{
	if (rigLoaded) return rig;
	auto model = nlohmann::ordered_json::parse(GameFiles::Load(GetProjectFile()));
	if (model.contains("Animation")) rig = std::make_shared<Animation::Rig>(Animation::Rig::Read(model.at("Animation")));
	rigLoaded = true;
	return rig;
}

void ResourceModel::SetRig(std::shared_ptr<const Animation::Rig> loaded)
{
	rig = std::move(loaded);
	rigLoaded = true;
}

void ResourceModel::ReleaseRig()
{
	rig.reset();
	rigLoaded = false;
}

ResourceModel::ResourceModel(std::string uuid) : Resource(uuid, RESOURCE_TYPE::MODEL)
{
}

void ResourceModel::PlanDelete()
{
	for (ResourceMesh* res : meshes)
	{
		res->PlanDelete();
	}
}

void ResourceModel::CleanMeshInstances()
{
	for (auto* mesh : meshes)
	{
		mesh->CleanInstance();
	}
}

nlohmann::JsonData ResourceModel::SaveUnique(nlohmann::JsonData data)
{
	std::vector<nlohmann::ordered_json> aux;

	for (ResourceMesh* mesh : meshes)
	{
		nlohmann::JsonData meshData;
		aux.emplace_back(mesh->SaveUnique(meshData).data);
	}

	data.data.emplace("Model Meshes", aux);
	if (!importedMaterials.empty()) data.data["Imported Materials"] = importedMaterials;

	return data;
}

void ResourceModel::LoadUnique(nlohmann::JsonData data)
{
	if (data.data.contains("Imported Materials") && data.data.at("Imported Materials").is_object())
		importedMaterials = data.data.at("Imported Materials");
	std::vector<nlohmann::ordered_json> aux;

	aux = data.data["Model Meshes"].get<nlohmann::ordered_json>();

	if (aux.size() > 0)
	{
		for (int i = 0; i < aux.size(); ++i)
		{
			nlohmann::JsonData meshData;
			meshData.data = aux.at(i);

			meshes.push_back(new ResourceMesh(meshData.GetString("Uuid")));
			meshes[i]->modelUuid = uuid;
			meshes[i]->SetProjectFile(meshData.GetString("Project Path"));

			ResourceProperties::Instance()->resources[meshes[i]->GetUUID()] = meshes[i];
		}
	}
}
