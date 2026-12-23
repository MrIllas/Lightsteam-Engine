#include "ResourceShader.h"

#include "ShaderManager.h"
#include "Material.h"
#include "ModuleResources.h"

ResourceShader::ResourceShader(std::string uuid) : Resource(uuid, RESOURCE_TYPE::SHADER)
{
}

ResourceShader::~ResourceShader()
{
}

void ResourceShader::CleanInstance()
{
	if (matRef != nullptr)
	{
		matRef->clear();
		RELEASE(matRef);
	}

	if (shader != nullptr) RELEASE(shader);
}

void ResourceShader::PlanDelete()
{
	if (matRef == nullptr) return;
	for (int i = 0; i < matRef->size(); ++i)
	{
		matRef->at(i)->LoseShader(uuid);
		matRef->at(i) = nullptr;
	}

	matRef->clear();
}

void ResourceShader::SetShaderToMat(Material* mat)
{
	auto compiled = ShaderManager::ImportFromProject(this);
    auto* current=mat->GetShader();
    if (!compiled) {
        if (!current) {
            mat->SetShader(ShaderManager::BaseShader());
            mat->missingShader=uuid;
        }
        return;
    }
    if (current==compiled) return;
    auto* old=current?ResourceProperties::Instance()->Find<ResourceShader>(current->uuid.c_str()):nullptr;
    if (!matRef) matRef=new std::vector<Material*>();
    matRef->reserve(matRef->size()+1);
    mat->SetShader(compiled);
    matRef->push_back(mat);
    IncreaseRC();
    if (old) old->RemoveShaderFromMat(mat);
}

void ResourceShader::Rebind(Material* from, Material* to)
{
    if (matRef) for (auto& m:*matRef) if (m==from) { m=to; return; }
}

void ResourceShader::RemoveShaderFromMat(Material* mat)
{
	if (!matRef) return;
	auto it = std::find(matRef->begin(), matRef->end(), mat);

	if (it != matRef->end())
	{
		matRef->erase(it);
	} else return;

	DecreaseRC();
	if (shader == nullptr) LOG(LOG_TYPE::ATTENTION, "RC 0: Unloading shader '%s' from memory!", GetProjectFile().c_str());
}

void ResourceShader::SetShader(Shader* shader)
{
	this->shader = shader; 
	shader->uuid = uuid;
}

#pragma region Save&Load
nlohmann::JsonData ResourceShader::SaveUnique(nlohmann::JsonData data)
{
	data.SetInt("Binary Format", this->binaryFormat);
	return data;
}

void ResourceShader::LoadUnique(nlohmann::JsonData data)
{
	this->binaryFormat = data.GetInt("Binary Format");
}
#pragma endregion