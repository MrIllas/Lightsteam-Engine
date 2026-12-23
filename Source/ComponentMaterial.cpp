#include "ComponentMaterial.h"
#include "ResourceShader.h"
#include <stdexcept>

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_sdl3.h"

#include "Material.h"

#include "ShaderManager.h"
#include "Shader.h"
#include "ShaderUniform.h"

#include "ModuleResources.h"
#include "ResourceMaterial.h"

ComponentMaterial::ComponentMaterial(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = MATERIAL;

	resInstance = ResourceProperties::Instance();
}

void ComponentMaterial::Isolate()
{
	if (isolated || !material) return;
	CopyRuntime(*material);
}

void ComponentMaterial::CopyRuntime(Material& source)
{
    auto copy = std::make_unique<Material>();
    nlohmann::JsonData data;
    data.SetString("Name", source.name);
    data.SetString("UUID", source.uuid);
    if (auto shader=source.GetShader()) data.SetString("Shader Uuid",source.missingShader.empty()?shader->uuid:source.missingShader);
    data.data["Uniforms"]=source.SerializedUniforms();
    copy->Load(data);
    if (isolated) delete material;
    else if (material) {
        auto original=resInstance->Find<ResourceMaterial>(material->uuid.c_str());
        if (!original) throw std::runtime_error("Missing runtime material source.");
        original->RemoveMaterialFromComponent(this);
    }
    material=copy.release();
    isolated=true;
    missingMaterial.clear();
}

ComponentMaterial::~ComponentMaterial()
{
	if (isolated) { delete material; return; }
	if (!material) return;
    if (auto* r=resInstance->Find<ResourceMaterial>(material->uuid.c_str()))
        r->RemoveMaterialFromComponent(this);
}

void ComponentMaterial::Init()
{
	//resInstance = ResourceProperties::Instance();
}

void ComponentMaterial::Update()
{

}

#pragma region GUI Related
static void AssignShader(ResourceShader* resource, Material* material)
{
    try { resource->SetShaderToMat(material); }
    catch (const std::exception& e) { LOG(LOG_TYPE::ERRO,"Could not assign shader '%s': %s",resource->GetName().c_str(),e.what()); }
}

void ComponentMaterial::UpdateGUI()
{
	if (!material && !missingMaterial.empty()) {
		ImGui::TextWrapped("Missing Material: %s",missingMaterial.c_str());
        if (auto* restored=resInstance->Find<ResourceMaterial>(missingMaterial.c_str()); restored && !isolated) {
            if (ImGui::SmallButton("Retry material")) {
                try {
                    restored->ImportFromProject(this);
                    if (material) missingMaterial.clear();
                } catch (const std::exception& e) { LOG(LOG_TYPE::ERRO,"Could not restore material: %s",e.what()); }
            }
            ImGui::SameLine();
        }
		if (ImGui::SmallButton("Clear missing material")) missingMaterial.clear();
	}
	UpdateDragDrop();
	if (material && !material->missingShader.empty()) {
		ImGui::TextWrapped("Missing Shader: %s",material->missingShader.c_str());
        if (auto* restored=ResourceProperties::Instance()->Find<ResourceShader>(material->missingShader.c_str())) {
            if (ImGui::SmallButton("Retry shader")) AssignShader(restored,material);
            ImGui::SameLine();
        }
		if (ImGui::SmallButton("Clear missing shader")) material->SetShader(ShaderManager::BaseShader());
	}
	ShaderSelectorCombo();
	ImGui::Separator();
	ShaderCustomGUI();
}

void ComponentMaterial::UpdateDragDrop()
{
	std::string btnTxt = "EMPTY";

	ImGui::Button(material == nullptr ? btnTxt.c_str() : material->name.c_str(), { 50, 50 });

	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ContentBrowserItem"))
		{
			if (auto* res = resInstance->Find<ResourceMaterial>(static_cast<const char*>(payload->Data)))
			{
                if (!isolated && (!material || res->GetMaterial()!=material)) {
                    auto* previous=material?resInstance->Find<ResourceMaterial>(material->uuid.c_str()):nullptr;
                    if (res->GetMaterial()) res->SetMaterialToComponent(this);
                    else res->ImportFromProject(this);
                    if (material && material==res->GetMaterial()) {
                        missingMaterial.clear();
                        if (previous) previous->RemoveMaterialFromComponent(this);
                    }
                }
			}
		}
		ImGui::EndDragDropTarget();
	}
}

void ComponentMaterial::ShaderSelectorCombo()
{
	if (this->material == nullptr)return;

	std::string strSelected = "Select a shader";
	if (material->GetShader() != nullptr) strSelected = material->GetShader()->name;

	std::vector<ResourceShader*> shaderPool;

	if (ImGui::BeginCombo("##ShaderCombo", strSelected.c_str()))
	{
		shaderPool = resInstance->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER);

		std::string aux;

		for (int i = 0; i < shaderPool.size(); ++i)
		{
			aux = shaderPool[i]->GetName();
			aux += "##";
			aux += shaderPool[i]->GetUUID();
			if (ImGui::Selectable(aux.c_str()))
			{
				AssignShader(shaderPool[i],material);
			}
		}

		ImGui::EndCombo();
	}
}

void ComponentMaterial::ShaderCustomGUI()
{
	if (this->material == nullptr || this->material->GetShader() == nullptr) return;
	
	//Save Material button
	if (ImGui::Button("Save"))
	{
		ResourceMaterial* res = (ResourceMaterial*) ResourceProperties::Instance()->resources.at(this->material->uuid);
		this->material->Save(res->GetProjectFile());
		this->material->Save(res->GetAssetsFile());
	}

	//Custom Shader properties
	for (int i = 0; i < material->uniforms.size(); ++i)
	{
		if (material->uniforms[i] == nullptr) continue;
		if (material->uniforms[i]->name == "Projection" || material->uniforms[i]->name == "View" || material->uniforms[i]->name == "Model") continue;
		material->uniforms[i]->HandleShaderGUI();
	}
}
#pragma endregion


#pragma region Save/Load
nlohmann::ordered_json ComponentMaterial::SaveUnique(nlohmann::JsonData data)
{
	if (material != nullptr)
		data.SetString("Material Uuid", material->uuid);
	else if (!missingMaterial.empty()) data.SetString("Material Uuid",missingMaterial);

	return data.data;
}

void ComponentMaterial::LoadUnique(nlohmann::JsonData data)
{
	std::string materialUuid = data.GetString("Material Uuid");
    auto* res=resInstance->Find<ResourceMaterial>(materialUuid.c_str());
	if (!res) missingMaterial=materialUuid;
	if (res != nullptr)
	{
		if (res->GetMaterial() == nullptr)
			{ res->ImportFromProject(this); if (!material) missingMaterial=materialUuid; }
		else
		{
			res->SetMaterialToComponent(this);
			/*this->material = res->material;
			res->IncreaseRC();*/
		}
			
	}
	
}
#pragma endregion
