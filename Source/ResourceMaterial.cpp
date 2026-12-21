#include "ResourceMaterial.h"

#include "JsonUtils.h"
#include <fstream>
#include "CompMaterial.h"
#include "Material.h"

ResourceMaterial::ResourceMaterial(std::string uuid) : Resource(uuid, RESOURCE_TYPE::MATERIAL)
{
}

ResourceMaterial::~ResourceMaterial()
{

}

void ResourceMaterial::CleanInstance()
{
	if (compRef != nullptr)
	{
		compRef->clear();
		RELEASE(compRef);
	}

	if (material != nullptr)
	{
		LOG(LOG_TYPE::ATTENTION, "RC 0: Unloading material '%s' from memory!", libraryFile.c_str());
		RELEASE(material);
	}
}

void ResourceMaterial::PlanDelete()
{
	if (compRef == nullptr) return;
	for (int i = 0; i < compRef->size(); ++i)
	{
		compRef->at(i)->material = nullptr;
		compRef->at(i) = nullptr;
	}
	compRef->clear();
}

void ResourceMaterial::ImportToLibrary(Material* material)
{
	SetName(LibraryManager::GetFilename(assetsFile));
	std::string libDir = std::string(LIB_MATERIALS) + "/" + uuid + ".material";
	// A missing cache must preserve the authored shader and texture references.
	if (!material && LibraryManager::Exists(assetsFile))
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
			LibraryManager::SaveJSON(libDir, data.dump(4));
			SetLibraryFile(libDir);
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
	this->material->Save(libDir);
	this->material->Save(assetsFile);

	SetLibraryFile(libDir);

	//Unload Material
	RELEASE(this->material);
}

void ResourceMaterial::ImportFromLibrary(CompMaterial* comp)
{
	std::ifstream source(libraryFile, std::ios::binary);
	nlohmann::JsonData data;
	data.data = nlohmann::ordered_json::parse(source, nullptr, false);
	if (!data.data.is_object())
	{
		LOG(LOG_TYPE::ERRO, "Could not read material '%s'", libraryFile.c_str());
		comp->material = nullptr;
		return;
	}
	this->material = new Material("Material");
	this->material->Load(data);
	this->material->uuid = uuid;
	SetMaterialToComp(comp);
}

void ResourceMaterial::SetMaterialToComp(CompMaterial* comp)
{
	comp->material = this->material;
	IncreaseRC();

	if(compRef == nullptr) compRef = new std::vector<CompMaterial*>();

	compRef->push_back(comp);
}

void ResourceMaterial::RemoveMaterialFromComp(CompMaterial* comp)
{
	auto it = std::find(compRef->begin(), compRef->end(), comp);
	
	if (it != compRef->end())
	{
		compRef->erase(it);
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
