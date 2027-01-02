#include "ResourceModel.h"
#include "AnimationEdit.h"
#include "GameConfig.h"
#include "Globals.h"
#include "ModuleResources.h"
#include "ResourceMesh.h"

std::shared_ptr<const Animation::Rig> ResourceModel::AnimationRig()
{
	if (rigLoaded)
		return rig;
	const nlohmann::ordered_json model = nlohmann::ordered_json::parse(GameFiles::Load(GetProjectFile()));
	if (model.contains("Animation"))
	{
		std::shared_ptr<Animation::Rig> loaded = std::make_shared<Animation::Rig>(Animation::Rig::Read(model.at("Animation")));
		try
		{
			Animation::ApplyEdits(*loaded, clipEdits);
		}
		catch (const std::exception& e)
		{
			LOG(LOG_TYPE::ERRO, "Cannot apply the clip edits of %s: %s", assetsFile.c_str(), e.what());
		}
		rig = std::move(loaded);
	}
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

void ResourceModel::ModelImported()
{
	++clipRevision;
	ReleaseRig();
}

void ResourceModel::SetClipEdits(nlohmann::ordered_json edits)
{
	clipEdits = std::move(edits);
	++clipRevision;
	ReleaseRig();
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

nlohmann::JsonData ResourceModel::SaveUnique(nlohmann::JsonData data)
{
	std::vector<nlohmann::ordered_json> aux;

	for (ResourceMesh* mesh : meshes)
	{
		nlohmann::JsonData meshData;
		aux.emplace_back(mesh->SaveUnique(meshData).data);
	}

	data.data.emplace("Model Meshes", aux);
	if (!importedMaterials.empty())
		data.data["Imported Materials"] = importedMaterials;
	if (!clipEdits.empty())
		data.data["Clip Edits"] = clipEdits;

	return data;
}

void ResourceModel::LoadUnique(nlohmann::JsonData data)
{
	if (data.data.contains("Imported Materials") && data.data.at("Imported Materials").is_object())
		importedMaterials = data.data.at("Imported Materials");
	if (data.data.contains("Clip Edits") && data.data.at("Clip Edits").is_object())
		clipEdits = data.data.at("Clip Edits");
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

bool ResourceModel::HasRig() const
{
	return rigLoaded;
}

const nlohmann::ordered_json& ResourceModel::ClipEdits() const
{
	return clipEdits;
}

uint64_t ResourceModel::ClipRevision() const
{
	return clipRevision;
}
