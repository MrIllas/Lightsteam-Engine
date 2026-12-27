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

void ResourceModel::ReleaseRig()
{
	rig.reset();
	rigLoaded = false;
}

ResourceModel::ResourceModel(std::string uuid) : Resource(uuid, RESOURCE_TYPE::MODEL)
{
	/*meshes = new std::map<std::string, SubMeshResource*>();*/
}

ResourceModel::~ResourceModel()
{
}

void ResourceModel::CleanInstance()
{
	/*if (meshRendererMap != nullptr)
	{
		for (auto const& mesh : *meshRendererMap)
		{
			if (mesh.second != nullptr)
			{
				RELEASE(meshRendererMap->at(mesh.first)->meshRenderer);
				RELEASE(meshRendererMap->at(mesh.first));
			}
		}
	}*/

	// meshRendererMap->clear(); //Not releasin SubMeshResource* only Mesh Renderer!!!
	// RELEASE(meshRendererMap)

	// for (ResourceMesh* res : meshes)
	//{
	//	//res->CleanInstance();
	//	//RELEASE(res);
	//	res = nullptr;
	//}
	// meshes.clear();
}

void ResourceModel::PlanDelete()
{
	/*if (meshRendererMap != nullptr)
	{
		for (auto const& mesh : *meshRendererMap)
		{
			if (mesh.second != nullptr)
			{
				meshRendererMap->at(mesh.first)->meshRenderer->planDelete = true;
			}
		}
	}*/
	for (ResourceMesh* res : meshes)
	{
		res->PlanDelete();
	}
}

void ResourceModel::CleanMeshRendererMap()
{
	/*if (meshRendererMap != nullptr)
	{
		for (auto const& mesh : *meshRendererMap)
		{
			if (mesh.second != nullptr)
			{
				RELEASE(meshRendererMap->at(mesh.first)->meshRenderer);
				meshRendererMap->at(mesh.first)->referenceCount = 0;
			}
		}
	}*/

	if (meshes.size() != 0)
	{
		for (auto mesh : meshes)
		{
			mesh->CleanInstance();
		}
	}
}

nlohmann::JsonData ResourceModel::SaveUnique(nlohmann::JsonData data)
{
	std::vector<nlohmann::ordered_json> aux;

	for (ResourceMesh* mesh : meshes)
	{
		nlohmann::JsonData meshData;


		/*meshData.SetString("Uuid", mesh.first);
		meshData.SetString("Project Path", mesh.second->projectPath);*/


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

	// if (meshes.size == nullptr) meshRendererMap = new std::map<std::string, SubMeshResource*>();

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

			/*SubMeshResource* subRes = new SubMeshResource();
			subRes->projectPath = meshData.GetString("Project Path");


			meshRendererMap->emplace(meshData.GetString("Uuid"), subRes);*/
		}
	}
}
