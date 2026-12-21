#include <algorithm>
#include "CompCamera.h"

#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "CompTransform.h"

#include "Renderer.h"
#include "MeshRenderer.h"

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_sdl3.h"

CompCamera::CompCamera(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CAMERA;

	camInstance = CameraProperties::Instance();

	if (camInstance->gameCameras.size() == 0)
	{
		isMainCamera = true;
		camInstance->mainCameraId = 0;
	}
	else isMainCamera = false;

	//Includes camera to the list of game cameras.
	camInstance->gameCameras.emplace_back(this);

	numOfMeshes = 0;
	SetFustrumBox();
}

CompCamera::~CompCamera()
{
	auto& cameras = camInstance->gameCameras;
	auto found = std::find(cameras.begin(), cameras.end(), this);
	if (found != cameras.end())
	{
		auto& active = camInstance->mainCameraId;
		if (found - cameras.begin() < active) --active;
		cameras.erase(found);
		if (cameras.empty()) active = -1;
		else if (isMainCamera)
		{
			active = 0;
			cameras.front()->isMainCamera = true;
		}
	}

	RELEASE(frustumMesh->mesh);
	RELEASE(frustumMesh);
}

void CompCamera::Init()
{

}

void CompCamera::Update()
{
	CompTransform* transform = owner->GetComponent<CompTransform>(TRANSFORM);
	
	if (transform != nullptr)
	{

		float4x4 aux = camera.frustum.WorldMatrix();
		aux.SetRotatePart(transform->GetRotationAsQuat());
		camera.frustum.SetWorldMatrix(aux.Float3x4Part());

		camera.Position = transform->position;
		camera.Reference = transform->position;
		camera.frustum.pos = transform->position;

		//Frustum Mesh Debug
		if (frustumMesh == nullptr) return;
		frustumMesh->model = transform->GetWorldMatrix();
		camInstance->editorCamera.renderer->QueueDebug(frustumMesh);
	}

	if (camera.renderer != nullptr) numOfMeshes = camera.renderer->numOfMeshes;
}

void CompCamera::UpdateGUI()
{
	if (isMainCamera) ImGui::Text("Im the main 'Game' camera!");

	ImGui::NewLine();
	
	std::string aux = "Num. of meshes in frustum: ";
	aux += std::to_string(numOfMeshes);
	ImGui::Text(aux.c_str());

}

void CompCamera::SetFustrumBox()
{
	Meshe mesh;
	float3 cornersArr[8];
	camera.frustum.farPlaneDistance = 10;
	camera.frustum.front = -camera.Z;

	camera.frustum.GetCornerPoints(cornersArr);
	camera.frustum.farPlaneDistance = 500.0f;
	camera.frustum.front = camera.Z;

	for (int i = 0; i < 8; ++i)
	{
		Vertex v;
		v.position = cornersArr[i];
		mesh.vertices.emplace_back(v);
	}
	mesh.indices.reserve(16);

	mesh.indices = {
		0, 1, 2, 3,
		4, 5, 6, 7,
		0, 4, 1, 5,
		2, 6, 3, 7,
		3, 1, 0, 2,
		6, 4, 7, 5
	};
	frustumMesh = new DebugMesh( new MeshRenderer(mesh, false), float4x4::identity);
}

#pragma region Save/Load
nlohmann::ordered_json CompCamera::SaveUnique(nlohmann::JsonData data)
{
	data.SetBool("Main_camera", isMainCamera);

	return data.data;
}

void CompCamera::LoadUnique(nlohmann::JsonData data)
{
	if (!data.GetBool("Main_camera")) return;
	auto& cameras = camInstance->gameCameras;
	auto& active = camInstance->mainCameraId;
	cameras.at(active)->isMainCamera = false;
	active = static_cast<int>(std::find(cameras.begin(), cameras.end(), this) - cameras.begin());
	isMainCamera = true;
}

#pragma endregion Save & Load