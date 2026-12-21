#include "ComponentMaterial.h"

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_sdl3.h"

#include "ProjectFolder.h"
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
	auto resource = static_cast<ResourceMaterial*>(resInstance->resources.at(material->uuid));
	auto copy = std::make_unique<Material>();
	nlohmann::JsonData data;
	data.SetString("Name", material->name);
	data.SetString("UUID", material->uuid);
	if (auto shader = material->GetShader()) data.SetString("Shader Uuid", shader->uuid);
	for (auto* uniform : material->uniforms) data.data["Uniforms"].push_back(uniform->GetJSON());
	copy->Load(data);
	resource->RemoveMaterialFromComponent(this);
	material = copy.release();
	isolated = true;
}

ComponentMaterial::~ComponentMaterial()
{
	if (isolated) { delete material; return; }
	if (!material) return;
	auto& resources = ResourceProperties::Instance()->resources;
	auto found = resources.find(material->uuid);
	if (found != resources.end() && found->second)
		static_cast<ResourceMaterial*>(found->second)->RemoveMaterialFromComponent(this);
}

void ComponentMaterial::Init()
{
	//resInstance = ResourceProperties::Instance();
}

void ComponentMaterial::Update()
{

}

#pragma region GUI Related
void ComponentMaterial::UpdateGUI()
{
	UpdateDragDrop();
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
			IM_ASSERT(payload->DataSize == sizeof(ProjectItem));
			const ProjectItem item = *static_cast<const ProjectItem*>(payload->Data);

			if (item.extension == "material")
			{
				ResourceMaterial* res = (ResourceMaterial*)ResourceProperties::Instance()->resources.at(item.resUuid);

				//Clean previous (if there is one)
				if (this->material != nullptr)
				{
					ResourceMaterial* delRes = (ResourceMaterial*) ResourceProperties::Instance()->resources.at(material->uuid);
					delRes->RemoveMaterialFromComponent(this);

				}
				//Import
				if (res->GetMaterial() == nullptr)
				{
					res->ImportFromProject(this);
				}
				else
				{
					res->SetMaterialToComponent(this);
					//res->IncreaseRC();
				}

			}
		}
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
				//Clean current Shader
				if (material->GetShader() != nullptr)
				{
					if (!material->GetShader()->uuid.empty())
					{
						ResourceShader* ress = (ResourceShader*)resInstance->resources.at(material->GetShader()->uuid);
						if (ress != nullptr) ress->RemoveShaderFromMat(material);
						//if (ress->shader == nullptr) LOG(LOG_TYPE::ATTENTION, "RC 0: Unloading shader '%s' from memory!", ress->GetProjectFile().c_str());
					}
				}

				//Set new shader
				/*material->SetShader(ShaderManager::ImportFromProject(shaderPool[i]));
				shaderPool[i]->IncreaseRC();*/

				shaderPool[i]->SetShaderToMat(material);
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

	return data.data;
}

void ComponentMaterial::LoadUnique(nlohmann::JsonData data)
{
	std::string materialUuid = data.GetString("Material Uuid");
	ResourceMaterial* res = nullptr;

	ResourceProperties* resP = ResourceProperties::Instance();
	if (ResourceProperties::Instance()->resources.count(materialUuid) == 1)
		res = (ResourceMaterial*)ResourceProperties::Instance()->resources.at(materialUuid);
	
	if (res != nullptr)
	{
		if (res->GetMaterial() == nullptr)
			res->ImportFromProject(this);
		else
		{
			res->SetMaterialToComponent(this);
			/*this->material = res->material;
			res->IncreaseRC();*/
		}
			
	}
	
}
#pragma endregion