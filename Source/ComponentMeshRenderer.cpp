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
    if (resource && resource->meshRenderer && resource->meshRenderer->planDelete)
        resource=nullptr;
}

bool ComponentMeshRenderer::Bounds(float4x4& pose,AABB& box,const float4x4* supplied) const
{
    if (!active || !resource || !resource->meshRenderer || resource->meshRenderer->planDelete) return false;
    auto* transform=owner->GetComponent<ComponentTransform>(TRANSFORM);
    if (!transform) return false;
    pose=supplied?*supplied:transform->GetWorldMatrix();
    if (!pose.IsFinite()) return false;
    auto local=resource->meshRenderer->mesh.localAABB;
    if (!local.IsFinite()) return false;
    float3 corners[8];
    local.GetCornerPoints(corners);
    const auto world=pose.Transposed();
    box.SetNegativeInfinity();
    for (auto corner:corners) {
        auto point=world.TransformPos(corner);
        if (!point.IsFinite()) return false;
        box.Enclose(point);
    }
    return box.IsFinite();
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
		if (missingMesh.empty()) ImGui::Text("No mesh loaded!");
		else {
			ImGui::TextWrapped("Missing Mesh: %s", missingMesh.c_str());
			if (ImGui::SmallButton("Clear missing mesh")) { missingMesh.clear(); missingModel.clear(); }
		}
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
			const auto* id = static_cast<const char*>(payload->Data);
			auto* resources = ResourceProperties::Instance();
			if (resources->Find<ResourceMesh>(id))
			{
				AssignMesh(id);
			}
		}
		ImGui::EndDragDropTarget();
	}
}

void ComponentMeshRenderer::Render(Shader* shader, Shader* debugShader, const CameraMatrices& camera, bool game, const float4x4* pose)
{
	if (!active || resource == nullptr) return;

	if (owner->GetComponent<ComponentMaterial>(MATERIAL) != nullptr && owner->GetComponent<ComponentTransform>(TRANSFORM) != nullptr)
	{
		Material* mat = owner->GetComponent<ComponentMaterial>(MATERIAL)->material;

		if (mat != nullptr)
		{
			if (game)
				resource->meshRenderer->LiteDraw(mat,
					pose ? *pose : owner->GetComponent<ComponentTransform>(TRANSFORM)->GetWorldMatrix(),
				camera);
			else
				resource->meshRenderer->FullDraw(mat,
					debugShader,
					pose ? *pose : owner->GetComponent<ComponentTransform>(TRANSFORM)->GetWorldMatrix(),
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
void ComponentMeshRenderer::AssignMesh(const std::string& id)
{
	auto* pool=ResourceProperties::Instance();
    auto* next=pool->Find<ResourceMesh>(id.c_str());
    if (!next && !id.empty()) { if (!resource) missingMesh=id; return; }
    if (next) pool->LoadResource(id);
    missingModel.clear();
    missingMesh.clear();
	if (resource) resource->DecreaseRC();
	resource = next;
}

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
	} else if (!missingMesh.empty()) {
		data.SetString("Mesh Uuid",missingMesh);
		data.SetString("Model Uuid",missingModel);
	}
	
	data.SetInt("Normals", (int) normals);
	data.SetFloat("Normals_Magnitude", normalsMagnitude);

	return data.data;
}

void ComponentMeshRenderer::LoadUnique(nlohmann::JsonData data)
{
	std::string meshToLoad(data.GetString("Mesh Uuid"));
	std::string modelToLoad(data.GetString("Model Uuid"));

    auto* candidate=ResourceProperties::Instance()->Find<ResourceMesh>(meshToLoad.c_str());
    if (candidate && (modelToLoad.empty() || candidate->modelUuid==modelToLoad))
        AssignMesh(meshToLoad);
    else if (!resource) { missingMesh=meshToLoad; missingModel=modelToLoad; }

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
