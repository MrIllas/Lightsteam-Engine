#include <algorithm>
#include "ComponentCamera.h"

#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "ComponentTransform.h"
#include "Tools/MathGeoLibUtilities.h"

ComponentCamera::ComponentCamera(GameObject* owner, std::string uuid) : Component(owner, uuid)
{
	this->type = CAMERA;
	camera.frustum.positiveZ = true;
	static uint64_t nextToken = 0;
	token = ++nextToken;

	camInstance = CameraProperties::Instance();

	if (camInstance->mainCameraId < 0)
	{
		isMainCamera = true;
		camInstance->mainCameraId = int(camInstance->gameCameras.size());
	}
	else
		isMainCamera = false;

	// Includes camera to the list of game cameras.
	camInstance->gameCameras.emplace_back(this);
}

ComponentCamera::~ComponentCamera()
{
	std::vector<ComponentCamera*>& cameras = camInstance->gameCameras;
	std::vector<ComponentCamera*>::iterator found = std::find(cameras.begin(), cameras.end(), this);
	if (found != cameras.end())
	{
		int& active = camInstance->mainCameraId;
		if (found - cameras.begin() < active)
			--active;
		cameras.erase(found);
		if (cameras.empty())
			active = -1;
		else if (isMainCamera)
		{
			active = -1;
			for (ComponentCamera* candidate : cameras)
			{
				if (!candidate->Eligible())
					continue;
				candidate->MakeMain();
				break;
			}
		}
	}
}

void ComponentCamera::MakeMain()
{
	if (!Eligible())
		throw std::runtime_error("Choose an active screen camera");
	for (size_t i = 0; i < camInstance->gameCameras.size(); ++i)
	{
		ComponentCamera* c = camInstance->gameCameras[i];
		c->isMainCamera = c == this;
		if (c == this)
			camInstance->mainCameraId = int(i);
	}
}

void ComponentCamera::ApplySettings(const nlohmann::ordered_json& data)
{
	if (isMainCamera && data.value("renderMode", int(camera.options.mode)) == int(CameraOptions::Mode::Texture))
		throw std::runtime_error("Select another Main Camera before switching to Render Texture");
	const CameraOptions::Mode oldMode = camera.options.mode;
	const std::string oldTarget = camera.options.target;
	camera.Configure(data);
	// A Render Texture shows up inside the picture of another camera, which adds the effects there.
	if (oldMode != CameraOptions::Mode::Texture && camera.options.mode == CameraOptions::Mode::Texture && !data.contains("postProcessing"))
		camera.options.postProcessing = false;
	if (camera.options.mode != oldMode || camera.options.target != oldTarget)
		camera.picking.reset();
}

bool ComponentCamera::Eligible() const
{
	return camera.options.mode != CameraOptions::Mode::Texture && ActiveInScene();
}

bool ComponentCamera::ActiveInScene() const
{
	if (!active || !owner || !owner->GetComponent<ComponentTransform>(TRANSFORM))
		return false;
	for (GameObject* node = owner; node; node = node->parent)
	{
		if (!node->active)
			return false;
	}
	return true;
}

void ComponentCamera::SyncTransform()
{
	if (ComponentTransform* t = owner->GetComponent<ComponentTransform>(TRANSFORM))
	{
		camera.SyncTransform(*t);
	}
}

void ComponentCamera::ApplyIsometricPreset()
{
	ComponentTransform* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!transform)
		return;
	ApplySettings({{"projection", 1}, {"pixelZoom", 1.f}, {"smoothPan", true}, {"snapDuringTurns", false}});
	Quat rotation = Quat::RotateY(math::DegToRad(45.f)) * Quat::RotateX(math::DegToRad(35.26439f));
	if (owner->parent)
	{
		ComponentTransform* parent = owner->parent->GetComponent<ComponentTransform>(TRANSFORM);
		if (parent)
			rotation = parent->GetWorldRotation().Conjugated() * rotation;
	}
	transform->rotation = MathGeoLibUtilities::ToEulerDegrees(rotation);
	SyncTransform();
}

void ComponentCamera::Update()
{
	SyncTransform();
}

#pragma region Save/Load
nlohmann::ordered_json ComponentCamera::SaveUnique(nlohmann::JsonData data)
{
	data.SetBool("Main_camera", isMainCamera);
	data.data["Camera"] = camera.Settings();

	return data.data;
}

void ComponentCamera::LoadUnique(nlohmann::JsonData data)
{
	const nlohmann::ordered_json::iterator settings = data.data.find("Camera");
	if (settings != data.data.end())
		camera.Configure(*settings);
	if (!data.GetBool("Main_camera"))
	{
		if (isMainCamera && camera.options.mode == CameraOptions::Mode::Texture)
		{
			isMainCamera = false;
			camInstance->mainCameraId = -1;
		}
		return;
	}

	std::vector<ComponentCamera*>& cameras = camInstance->gameCameras;
	int& active = camInstance->mainCameraId;
	if (size_t(active) < cameras.size())
		cameras[active]->isMainCamera = false;
	active = static_cast<int>(std::find(cameras.begin(), cameras.end(), this) - cameras.begin());
	isMainCamera = true;
}

#pragma endregion Save& Load
