#include <algorithm>
#include "ComponentCamera.h"

#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "ComponentTransform.h"

#include "Renderer.h"

#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_sdl3.h"

ComponentCamera::ComponentCamera(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CAMERA;
	static uint64_t nextToken=0;
	token=++nextToken;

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
}

ComponentCamera::~ComponentCamera()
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
}

bool ComponentCamera::Eligible() const
{
    if (!active || !owner || !owner->GetComponent<ComponentTransform>(TRANSFORM)) return false;
    for (auto* node=owner;node;node=node->parent) if (!node->active) return false;
    return true;
}

void ComponentCamera::Init()
{

}

void ComponentCamera::SyncTransform()
{
    if (auto t=owner->GetComponent<ComponentTransform>(TRANSFORM)) {
        auto world=t->GetWorldMatrix().Transposed();
        auto m=camera.frustum.WorldMatrix();
        auto q=t->GetRotationAsQuat();
        for (auto p=owner->parent; p; p=p->parent) {
            auto parent=p->GetComponent<ComponentTransform>(TRANSFORM);
            if (!parent) break;
            q=parent->GetRotationAsQuat()*q;
        }
        m.SetRotatePart(q);
        camera.frustum.SetWorldMatrix(m);
        camera.Position=camera.Reference=camera.frustum.pos=world.TranslatePart();
    }
}

void ComponentCamera::Update()
{
	SyncTransform();
	numOfMeshes = camInstance->boundToken==token && camInstance->gameView.renderer ? camInstance->gameView.renderer->numOfMeshes : 0;
}

void ComponentCamera::UpdateGUI()
{
	if (isMainCamera) ImGui::Text("Im the main 'Game' camera!");

	ImGui::NewLine();
	
	std::string aux = "Num. of meshes in frustum: ";
	aux += std::to_string(numOfMeshes);
	ImGui::Text(aux.c_str());

}

#pragma region Save/Load
nlohmann::ordered_json ComponentCamera::SaveUnique(nlohmann::JsonData data)
{
	data.SetBool("Main_camera", isMainCamera);

	return data.data;
}

void ComponentCamera::LoadUnique(nlohmann::JsonData data)
{
	if (!data.GetBool("Main_camera")) return;
	auto& cameras = camInstance->gameCameras;
	auto& active = camInstance->mainCameraId;
	if (size_t(active)<cameras.size()) cameras[active]->isMainCamera = false;
	active = static_cast<int>(std::find(cameras.begin(), cameras.end(), this) - cameras.begin());
	isMainCamera = true;
}

#pragma endregion Save & Load