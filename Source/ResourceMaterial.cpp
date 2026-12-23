#include "ResourceMaterial.h"
#include "GameConfig.h"

#include "JsonUtils.h"
#include <fstream>
#include <memory>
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
		componentRef->at(i)->missingMaterial=uuid;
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
    std::unique_ptr<Material> staged(material);
    if (!staged) {
        staged=std::make_unique<Material>(name);
        staged->SetDefaultShader(nullptr);
    }
    staged->uuid=uuid;
    staged->Save(projectDir);
    staged->Save(assetsFile);
    SetProjectFile(projectDir);
}

void ResourceMaterial::ImportFromProject(ComponentMaterial* component)
{
	if (material) { SetMaterialToComponent(component); return; }
	auto source = GameFiles::load(projectFile);
	nlohmann::JsonData data;
	data.data = nlohmann::ordered_json::parse(source, nullptr, false);
	if (!data.data.is_object())
	{
		LOG(LOG_TYPE::ERRO, "Could not read material '%s'", projectFile.c_str());
		return;
	}
    auto next=std::make_unique<Material>();
    next->Load(data);
    next->uuid=uuid;
    if (!componentRef) componentRef=new std::vector<ComponentMaterial*>();
    componentRef->reserve(componentRef->size()+1);
    material=next.release();
    SetMaterialToComponent(component);
}

void ResourceMaterial::SetMaterialToComponent(ComponentMaterial* component)
{
    if (!componentRef) componentRef=new std::vector<ComponentMaterial*>();
    if (std::find(componentRef->begin(),componentRef->end(),component)!=componentRef->end()) return;
    componentRef->push_back(component);
    component->material=material;
    IncreaseRC();
}

void ResourceMaterial::RemoveMaterialFromComponent(ComponentMaterial* component)
{
	if (!componentRef) return;
	auto it = std::find(componentRef->begin(), componentRef->end(), component);
	
	if (it != componentRef->end())
	{
		componentRef->erase(it);
	} else return;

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
