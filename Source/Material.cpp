#include "Material.h"
#include <algorithm>
#include <set>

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
        if (auto* previous=ResourceProperties::Instance()->Find<ResourceShader>(shader->uuid.c_str()))
            previous->RemoveShaderFromMat(this);
	}
	CleanUniforms();
}

Shader* Material::GetShader()
{
    if (shader && shader->ID != layoutID) SetShader(shader);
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
    SetShader(ShaderManager::BaseShader());
    if (!resource) return;
    for (auto* u:uniforms) if (u->isTexture()) {
        nlohmann::JsonData saved;
        saved.data=u->GetJSON();
        saved.data["Value"]=resource->GetUUID();
        u->SetJSON(saved);
    }
}

void Material::LoseShader(const std::string& id)
{
    auto values=SerializedUniforms();
    SetShader(ShaderManager::BaseShader());
    retained.swap(values);
    missingShader=id;
}

void Material::SetShader(Shader* next)
{
    const bool restoring = next && !missingShader.empty() && next->uuid==missingShader;
    const bool reloading = next && next==shader && layoutID!=next->ID && missingShader.empty();
    std::vector<nlohmann::ordered_json> saved;
    if (restoring || reloading) saved=SerializedUniforms();
    std::vector<ShaderUniform*> fields;
    try {
        if (next) next->VariableParser(fields);
        for (auto* field:fields) {
            auto it=std::find_if(saved.begin(),saved.end(),[&](const auto& entry) {
                return entry.at("Name")==field->name && entry.at("Type")==field->type;
            });
            if (it==saved.end()) continue;
            nlohmann::JsonData data;
            data.data=*it;
            field->SetJSON(data);
            saved.erase(it);
        }
    } catch (...) {
        for (auto* field:fields) delete field;
        throw;
    }
    missingShader.clear();
    retained.swap(saved);
    CleanUniforms();
    uniforms.swap(fields);
    shader=next;
    layoutID=next?next->ID:0;
}

std::vector<nlohmann::ordered_json> Material::SerializedUniforms()
{
    auto values=retained;
    if (missingShader.empty())
        for (auto* field:uniforms) values.push_back(field->GetJSON());
    return values;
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

        data.data.emplace("Uniforms",SerializedUniforms());
	}

	ProjectManager::SaveJSON(filepath, data.data.dump(4));
}

void Material::Load(nlohmann::JsonData data)
{
    Material next(data.GetString("Name"));
    next.uuid=data.GetString("UUID");
    auto id=data.GetString("Shader Uuid");
    auto* pool=ResourceProperties::Instance();
    if (auto* r=pool->Find<ResourceShader>(id.c_str())) r->SetShaderToMat(&next);
    else {
        next.SetShader(ShaderManager::BaseShader());
        next.missingShader=id;
    }
    std::set<std::pair<std::string,unsigned>> seen;
    if (data.data.contains("Uniforms")) {
        if (!data.data["Uniforms"].is_array()) throw std::runtime_error("Invalid material fields");
        for (auto& saved:data.data["Uniforms"]) {
            auto key=saved.at("Name").get<std::string>();
            if (!seen.emplace(key,saved.at("Type").get<unsigned>()).second)
                throw std::runtime_error("Duplicate material field "+key);
            auto it=std::find_if(next.uniforms.begin(),next.uniforms.end(),[&](auto* u) {
                return u->name==key && u->type==saved.at("Type");
            });
            if (it==next.uniforms.end() || !next.missingShader.empty()) next.retained.push_back(saved);
            else {
                nlohmann::JsonData field;
                field.data=saved;
                (*it)->SetJSON(field);
            }
        }
    }
    if (shader!=next.shader) {
        if (shader) if (auto* r=pool->Find<ResourceShader>(shader->uuid.c_str())) r->Rebind(this,&next);
        if (next.shader) if (auto* r=pool->Find<ResourceShader>(next.shader->uuid.c_str())) r->Rebind(&next,this);
    }
    std::swap(shader,next.shader);
    std::swap(layoutID,next.layoutID);
    uniforms.swap(next.uniforms);
    name.swap(next.name);
    uuid.swap(next.uuid);
    retained.swap(next.retained);
    missingShader.swap(next.missingShader);
}
#pragma endregion
