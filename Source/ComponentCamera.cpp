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
	static uint64_t nextToken = 0;
	token = ++nextToken;

	camInstance = CameraProperties::Instance();

	if (camInstance->mainCameraId < 0)
	{
		isMainCamera = true;
		camInstance->mainCameraId = int(camInstance->gameCameras.size());
	}
	else isMainCamera = false;

	// Includes camera to the list of game cameras.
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
			active = -1;
			for (auto* candidate : cameras)
			{
				if (!candidate->Eligible()) continue;
				candidate->MakeMain();
				break;
			}
		}
	}
}

void ComponentCamera::MakeMain()
{
	if (!Eligible()) throw std::runtime_error("Choose an active screen camera");
	for (size_t i = 0; i < camInstance->gameCameras.size(); ++i)
	{
		auto* c = camInstance->gameCameras[i];
		c->isMainCamera = c == this;
		if (c == this) camInstance->mainCameraId = int(i);
	}
}

void ComponentCamera::ApplySettings(const nlohmann::ordered_json& data)
{
	if (isMainCamera && data.value("renderMode", int(camera.options.mode)) == int(CameraOptions::Mode::Texture))
		throw std::runtime_error("Select another Main Camera before switching to Render Texture");
	auto oldMode = camera.options.mode;
	auto oldTarget = camera.options.target;
	camera.Configure(data);
	if (camera.options.mode != oldMode || camera.options.target != oldTarget) camera.picking.reset();
}

bool ComponentCamera::Eligible() const
{
	return camera.options.mode != CameraOptions::Mode::Texture && ActiveInScene();
}

bool ComponentCamera::ActiveInScene() const
{
	if (!active || !owner || !owner->GetComponent<ComponentTransform>(TRANSFORM)) return false;
	for (auto* node = owner; node; node = node->parent)
	{
		if (!node->active) return false;
	}
	return true;
}

void ComponentCamera::Init()
{
}

void ComponentCamera::SyncTransform()
{
	if (auto t = owner->GetComponent<ComponentTransform>(TRANSFORM))
	{
		auto world = t->GetWorldMatrix().Transposed();
		auto m = camera.frustum.WorldMatrix();
		auto q = t->GetRotationAsQuat();
		for (auto p = owner->parent; p; p = p->parent)
		{
			auto parent = p->GetComponent<ComponentTransform>(TRANSFORM);
			if (!parent) break;
			q = parent->GetRotationAsQuat() * q;
		}
		m.SetRotatePart(q);
		camera.frustum.SetWorldMatrix(m);
		camera.position = camera.reference = camera.frustum.pos = world.TranslatePart();
	}
}

void ComponentCamera::ApplyIsometricPreset()
{
	auto* transform = owner->GetComponent<ComponentTransform>(TRANSFORM);
	if (!transform) return;
	ApplySettings({{"projection", 1}, {"profile", RenderProfile::Polyx}, {"pixelFit", 0}, {"pixelRows", 270}, {"pixelZoom", 1.f},
		{"smoothPan", true}, {"snapDuringTurns", false}});
	auto rotation = Quat::RotateY(math::DegToRad(45.f)) * Quat::RotateX(math::DegToRad(-35.26439f));
	if (owner->parent)
	{
		auto* parent = owner->parent->GetComponent<ComponentTransform>(TRANSFORM);
		if (parent) rotation = parent->GetWorldRotation().Conjugated() * rotation;
	}
	transform->rotation = rotation.ToEulerXYZ() * RADTODEG;
	SyncTransform();
}

void ComponentCamera::Update()
{
	SyncTransform();
	numOfMeshes = camInstance->boundToken == token && camInstance->gameView.renderer ? camInstance->gameView.renderer->numOfMeshes : 0;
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
	data.data["Camera"] = camera.Settings();

	return data.data;
}

void ComponentCamera::LoadUnique(nlohmann::JsonData data)
{
	const auto settings = data.data.find("Camera");
	if (settings != data.data.end()) camera.Configure(*settings);
	if (!data.GetBool("Main_camera"))
	{
		if (isMainCamera && camera.options.mode == CameraOptions::Mode::Texture)
		{
			isMainCamera = false;
			camInstance->mainCameraId = -1;
		}
		return;
	}

	// Starter scenes leave the lens unset. Resolve the profile first so saved
	// perspective cameras and explicit grid settings keep their authored values.
	if ((settings == data.data.end() || !settings->contains("projection")) &&
		!camera.options.texelSplatting && camera.Profile() == RenderProfile::Polyx)
	{
		nlohmann::ordered_json defaults = {{"projection", 1}};
		if (settings == data.data.end() || !settings->contains("pixelRows")) defaults["pixelRows"] = 180;
		if (settings == data.data.end() || !settings->contains("orthographicSize")) defaults["orthographicSize"] = 2.5f;
		camera.Configure(defaults);
	}

	auto& cameras = camInstance->gameCameras;
	auto& active = camInstance->mainCameraId;
	if (size_t(active) < cameras.size()) cameras[active]->isMainCamera = false;
	active = static_cast<int>(std::find(cameras.begin(), cameras.end(), this) - cameras.begin());
	isMainCamera = true;
}

#pragma endregion Save& Load
