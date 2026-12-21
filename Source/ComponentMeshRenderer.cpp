#include "ComponentMeshRenderer.h"

#include "ModuleCamera3D.h"
#include "Renderer.h"
#include "Shader.h"

#include "GameObject.h"
#include "ComponentTexture.h"
#include "ComponentMaterial.h"
#include "ComponentTransform.h"
#include "Material.h"

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_sdl3.h"

#include "MeshImporter.h"

#include "ModuleResources.h"
#include "ResourceModel.h"
#include "ResourceMesh.h"

ComponentMeshRenderer::ComponentMeshRenderer(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CO_TYPE::MESH_RENDERER;

	camInstance = CameraProperties::Instance();

	normals = Debug_Normals::OFF;
	SetNormalsString();
	normalsMagnitude = 0.25f;
}

ComponentMeshRenderer::~ComponentMeshRenderer()
{
	if (resource != nullptr)
	{
		/*if (!mesh->uuid.empty() && !mesh->modelUuid.empty())
		{*/
			//ResourceModel* resource = nullptr;

			//Needs to check if contains the resource since Resources are created after imporing the Model to the project.
			/*if(ResourceProperties::Instance()->resources.count(mesh->modelUuid))
				resource = (ResourceModel*) ResourceProperties::Instance()->resources[mesh->modelUuid];*/
		
			//if(resource != nullptr) resource->meshRendererMap->at(mesh->uuid)->DecreaseRC();
		//}
		resource->DecreaseRC();
	}
}

void ComponentMeshRenderer::Update()
{
	if (resource == nullptr ) return;

	if (resource->meshRenderer->planDelete)
	{
		resource = nullptr;
		return;
	}

	//Update AABB
	float4x4 aux = owner->GetComponent<ComponentTransform>(TRANSFORM)->GetWorldMatrix();
	//Generate global OBB
	obb = this->resource->meshRenderer->mesh.localAABB;
	obb.Transform(aux.Transposed());

	//Generate global AABB
	aabb.SetNegativeInfinity();
	aabb.Enclose(obb);

	if (auto editor = camInstance->editorCamera.renderer) editor->QueueMesh(this);

	if (camInstance->gameCameras.size() != 0 && camInstance->mainCameraId != -1)
	{
		if (camInstance->gameCameras.at(camInstance->mainCameraId)->camera.renderer != nullptr)
			camInstance->gameCameras.at(camInstance->mainCameraId)->camera.renderer->QueueMesh(this);
	}
}

void ComponentMeshRenderer::UpdateGUI()
{
	ImGui::NewLine();

	if (ImGui::BeginCombo("Normals", normalsString.c_str()))
	{
		if (ImGui::Selectable("NONE")) normals = Debug_Normals::OFF;
		if (ImGui::Selectable("VERTEX")) normals = Debug_Normals::VERTEX;
		if (ImGui::Selectable("FACE")) normals = Debug_Normals::FACE;
		if (ImGui::Selectable("BOTH")) normals = Debug_Normals::BOTH;
		SetNormalsString();

		ImGui::EndCombo();
	}
		
	ImGui::NewLine();

	MeshDrop();

	if (resource == nullptr)
	{
		ImGui::Text("No mesh loaded!");
	}
	else
	{
		//Vertex
		std::string txt = "Vertices: ";
		txt += std::to_string(resource->meshRenderer->mesh.vertices.size());
		ImGui::Text(txt.c_str());

		//Indices
		txt = "Indices: ";
		txt += std::to_string(resource->meshRenderer->mesh.indices.size());
		ImGui::Text(txt.c_str());

		//Faces
		txt = "Faces: ";
		txt += std::to_string(resource->meshRenderer->mesh.numFaces);
		ImGui::Text(txt.c_str());
	}
	
}

void ComponentMeshRenderer::MeshDrop()
{
	std::string buttonValue = "Drop mesh";
	ImGui::Button(buttonValue.c_str(), {100, 100});

	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("MeshCFF"))
		{
			IM_ASSERT(payload->DataSize == sizeof(std::string));
			std::string item = *static_cast<const std::string*>(payload->Data);

			std::string item2;

			size_t pos = item.find_last_of("/");
			if (pos != std::string::npos)
			{
				item2 = item.substr(pos + 1);
				item.erase(pos);
			}
			
			ResourceModel* model = (ResourceModel*)ResourceProperties::Instance()->resources[item];

			if (resource != nullptr)
			{
				/*ResourceModel* currentModel = (ResourceModel*)ResourceProperties::Instance()->resources[mesh->modelUuid];
				currentModel->meshRendererMap->at(mesh->uuid)->DecreaseRC();*/
				resource->DecreaseRC();
			}
				
			resource = (ResourceMesh*)ResourceProperties::Instance()->LoadResource(item2);

			//mesh = MeshImporter::ImportMeshFromProject(model, item2);
		}
	}

}

void ComponentMeshRenderer::Render(Shader* shader, Shader* debugShader, Camera* camera, bool game)
{
	if (!active || resource == nullptr) return;

	if (owner->GetComponent<ComponentMaterial>(MATERIAL) != nullptr && owner->GetComponent<ComponentTransform>(TRANSFORM) != nullptr)
	{
		Material* mat = owner->GetComponent<ComponentMaterial>(MATERIAL)->material;

		if (mat != nullptr)
		{
			if (game)
				resource->meshRenderer->LiteDraw(mat,
					owner->GetComponent<ComponentTransform>(TRANSFORM)->GetWorldMatrix(),
				camera);
			else
				resource->meshRenderer->FullDraw(mat,
					debugShader,
					owner->GetComponent<ComponentTransform>(TRANSFORM)->GetWorldMatrix(),
					camera,
					normals);
		}
		
	}
}

//MeshRenderer* ComponentMeshRenderer::GetMesh()
//{
//	return this->resource;
//}
//
void ComponentMeshRenderer::SetResourceMesh(ResourceMesh* resource)
{
	this->resource = resource;
}

#pragma region Save/Load
nlohmann::ordered_json ComponentMeshRenderer::SaveUnique(nlohmann::JsonData data)
{
	if (resource != nullptr)
	{
		data.SetString("Mesh Uuid", resource->meshRenderer->uuid);
		data.SetString("Model Uuid", resource->meshRenderer->modelUuid);
	}
	
	data.SetInt("Normals", (int) normals);
	data.SetFloat("Normals_Magnitude", normalsMagnitude);

	return data.data;
}

void ComponentMeshRenderer::LoadUnique(nlohmann::JsonData data)
{
	std::string meshToLoad(data.GetString("Mesh Uuid"));
	std::string modelToLoad(data.GetString("Model Uuid"));

	//ResourceModel* model = (ResourceModel*)ResourceProperties::Instance()->resources[modelToLoad];
	//mesh = MeshImporter::ImportMeshFromProject(model, meshToLoad);
	resource = (ResourceMesh*) ResourceProperties::Instance()->LoadResource(meshToLoad);
	//MeshImporter::ImportMeshFromProject(resource);

	normals = (Debug_Normals) data.GetInt("Normals");
	SetNormalsString();
	normalsMagnitude = data.GetFloat("Normals_Magnitude");
}

#pragma endregion Save & Load

void ComponentMeshRenderer::SetNormalsString()
{
	switch (normals)
	{
		case Debug_Normals::OFF: normalsString = "NONE"; break;
		case Debug_Normals::VERTEX: normalsString = "VERTEX"; break;
		case Debug_Normals::FACE: normalsString = "FACE"; break;
		case Debug_Normals::BOTH: normalsString = "BOTH"; break;
	}
}