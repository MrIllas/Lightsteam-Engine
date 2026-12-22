#include "Material.h"
#include <algorithm>

#include "ModuleResources.h"
#include "ResourceMaterial.h"
#include "ResourceShader.h"
#include "ShaderManager.h"

#include "ProjectManager.h"

#include "Shader.h"
#include "ShaderUniform.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"

Material::Material(std::string name)
{
	this->name = name;
}

Material::~Material()
{
	if (shader && !shader->uuid.empty())
	{
		auto& resources = ResourceProperties::Instance()->resources;
		auto found = resources.find(shader->uuid);
		if (found != resources.end() && found->second)
			static_cast<ResourceShader*>(found->second)->RemoveShaderFromMat(this);
	}
	CleanUniforms();
}

Shader* Material::GetShader()
{
    if (shader && shader->ID != layoutID)
    {
        std::vector<ShaderUniform*> updated;
        shader->VariableParser(updated);
        for (auto& field : updated)
            for (auto& old : uniforms)
                if (old && old->name == field->name && old->type == field->type)
                {
                    std::swap(old->value, field->value);
                    break;
                }
        CleanUniforms();
        uniforms.swap(updated);
        layoutID = shader->ID;
    }
    return shader;
}

void Material::CleanUniforms()
{
	for (int i = 0; i < uniforms.size(); ++i)
	{
		RELEASE(uniforms[i]);
	}
	uniforms.clear();
}

void Material::SetDefaultShader(ResourceTexture* resource)
{
	this->shader = ShaderManager::BaseShader();
	CleanUniforms();
	layoutID = 0;
	GetShader();
	
	for (int i = 0; i < uniforms.size(); ++i)
	{
		if (uniforms[i]->isTexture() && resource != nullptr && resource->texture != nullptr)
		{
			uniforms[i]->VariableDeleting();
			uniforms[i]->value = &resource->texture->texture;
		}
	}
}

void Material::SetShader(Shader* shader)
{
	missingShader.clear();
	this->shader = shader;
	CleanUniforms();

	layoutID = 0;
	GetShader();
}

#pragma region Save&Load

void Material::Save(std::string filepath)
{
	nlohmann::JsonData data;
	
	data.SetString("Name", this->name);
	data.SetString("UUID", this->uuid);

	if (GetShader() != nullptr)
	{
		data.SetString("Shader Uuid", missingShader.empty() ? shader->uuid : missingShader);

		if(shader->uuid.empty())
		{
			data.SetString("Shader Compile Version", BASE_SHADER_KEY);
		}
		else
			data.SetString("Shader Compile Version", ResourceProperties::Instance()->resources.at(shader->uuid)->GetVersion());

		std::vector<nlohmann::ordered_json> aux;
		//Save uniforms variables
		for (int i = 0; i < uniforms.size(); ++i)
		{
			aux.push_back(uniforms[i]->GetJSON());
		}
		data.data.emplace("Uniforms", aux);
	}

	ProjectManager::SaveJSON(filepath, data.data.dump(4));
}

void Material::Load(nlohmann::JsonData data)
{
	this->name = data.GetString("Name");
	this->uuid = data.GetString("UUID");

	if (shader && !shader->uuid.empty()) {
		if (auto* previous=ResourceProperties::Instance()->Find<ResourceShader>(shader->uuid.c_str()))
			previous->RemoveShaderFromMat(this);
	}
	SetShader(nullptr);
	std::string shaderUuid = data.GetString("Shader Uuid");

	auto& resources = ResourceProperties::Instance()->resources;
	auto found = resources.find(shaderUuid);
	if (found != resources.end() && found->second && found->second->GetType() == RESOURCE_TYPE::SHADER)
		static_cast<ResourceShader*>(found->second)->SetShaderToMat(this);
	else missingShader=shaderUuid;

    // Reflection order can change across compilers and shader reloads.
    if (!shader) shader = ShaderManager::BaseShader();
    GetShader();
    if (data.data.contains("Uniforms"))
        for (auto& saved : data.data["Uniforms"])
            for (auto* uniform : uniforms)
                if (saved.value("Name", "") == uniform->name && saved.value("Type", 0u) == uniform->type)
                {
                    nlohmann::JsonData field;
                    field.data = saved;
                    uniform->SetJSON(field);
                    break;
                }
}
#pragma endregion
