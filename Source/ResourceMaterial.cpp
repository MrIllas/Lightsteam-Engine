#include "ResourceMaterial.h"
#include "GameConfig.h"

#include "JsonUtils.h"
#include <fstream>
#include "ComponentMaterial.h"
#include "Material.h"

ResourceMaterial::ResourceMaterial(std::string uuid) : Resource(uuid, RESOURCE_TYPE::MATERIAL)
{
}

ResourceMaterial::~ResourceMaterial()
{

}

void ResourceMaterial::CleanInstance()
{
	if (componentRef != nullptr)
	{
		componentRef->clear();
		RELEASE(componentRef);
	}

	if (material != nullptr)
	{
		LOG(LOG_TYPE::ATTENTION, "RC 0: Unloading material '%s' from memory!", projectFile.c_str());
		RELEASE(material);
	}
}

void ResourceMaterial::PlanDelete()
{
	if (componentRef == nullptr) return;
	for (int i = 0; i < componentRef->size(); ++i)
	{
		componentRef->at(i)->material = nullptr;
		componentRef->at(i) = nullptr;
	}
	componentRef->clear();
}

void ResourceMaterial::ImportToProject(Material* material)
{
	SetName(ProjectManager::GetFilename(assetsFile));
	std::string projectDir = std::string(PROJECT_MATERIALS) + "/" + uuid + ".material";
	// A missing cache must preserve the authored shader and texture references.
	if (!material && ProjectManager::Exists(assetsFile))
	{
		std::ifstream source(assetsFile, std::ios::binary);
		if (!source)
		{
			LOG(LOG_TYPE::ERRO, "Cannot read material '%s'", assetsFile.c_str());
			return;
		}
		if (source.peek() != std::char_traits<char>::eof())
		{
			auto data = nlohmann::ordered_json::parse(source, nullptr, false);
			if (!data.is_object())
			{
				LOG(LOG_TYPE::ERRO, "Invalid material '%s'", assetsFile.c_str());
				return;
			}
			data["UUID"] = uuid;
			ProjectManager::SaveJSON(projectDir, data.dump(4));
			SetProjectFile(projectDir);
			return;
		}
	}
	if (material != nullptr)
	{
		this->material = material;
		this->material->uuid = uuid;
	}
	else
	{
		this->material = new Material(name);
		this->material->uuid = uuid;
		this->material->SetDefaultShader(nullptr);
	}

	//Save current material
	this->material->Save(projectDir);
	this->material->Save(assetsFile);

	SetProjectFile(projectDir);

	//Unload Material
	RELEASE(this->material);
}

void ResourceMaterial::ImportFromProject(ComponentMaterial* component)
{
	auto source = GameFiles::load(projectFile);
	nlohmann::JsonData data;
	data.data = nlohmann::ordered_json::parse(source, nullptr, false);
	if (!data.data.is_object())
	{
		LOG(LOG_TYPE::ERRO, "Could not read material '%s'", projectFile.c_str());
		component->material = nullptr;
		return;
	}
	this->material = new Material("Material");
	this->material->Load(data);
	this->material->uuid = uuid;
	SetMaterialToComponent(component);
}

void ResourceMaterial::SetMaterialToComponent(ComponentMaterial* component)
{
	component->material = this->material;
	IncreaseRC();

	if(componentRef == nullptr) componentRef = new std::vector<ComponentMaterial*>();

	componentRef->push_back(component);
}

void ResourceMaterial::RemoveMaterialFromComponent(ComponentMaterial* component)
{
	auto it = std::find(componentRef->begin(), componentRef->end(), component);
	
	if (it != componentRef->end())
	{
		componentRef->erase(it);
	}

	DecreaseRC();
}

#pragma region Save&Load
nlohmann::JsonData ResourceMaterial::SaveUnique(nlohmann::JsonData data)
{

	return data;
}

void ResourceMaterial::LoadUnique(nlohmann::JsonData data)
{

}
#pragma endregion
