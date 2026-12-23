#include <iostream>
#include "Application.h"
#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "ModuleInput.h"
#include "GameObject.h"
#include "ComponentTransform.h"

#include "MathGeoLib/include/Math/Quat.h"

#include "ImGui/imgui_internal.h"

#pragma region CameraProperties
CameraProperties::CameraProperties()
{
}

ComponentCamera* CameraProperties::Main() const
{
	if (size_t(mainCameraId) >= gameCameras.size()) return nullptr;
	auto* c = gameCameras[mainCameraId];
	return c && c->Eligible() ? c : nullptr;
}

bool CameraProperties::Bound(uint64_t scene) const
{
	if (!boundToken || scene != boundScene) return false;
	for (auto* c : gameCameras)
	{
		if (c->token == boundToken) return c->Eligible();
	}
	return false;
}

bool CameraProperties::Bind(uint64_t scene, float2 size)
{
	if (boundToken) return Bound(scene);
	auto* c = Main();
	if (!c || size.x < 1 || size.y < 1) return false;
	c->SyncTransform();
	gameView.frustum = c->camera.frustum;
	gameView.position = c->camera.position;
	gameView.reference = c->camera.reference;
	gameView.ResizeTarget(size);
	c->camera.SetAspectRatio(size.x / size.y);
	boundScene = scene;
	boundToken = c->token;
	return true;
}

CameraProperties* CameraProperties::Instance()
{
	if (cProps == nullptr) cProps = new CameraProperties();

	return cProps;
}

void CameraProperties::Delete()
{
	if (cProps != nullptr)
	{
		RELEASE(cProps);
	}
}

CameraProperties* CameraProperties::cProps = nullptr;
#pragma endregion Camera Properties Singleton Struct

ModuleCamera3D::ModuleCamera3D(Application* app, bool startEnabled) : Module(app, startEnabled)
{
	name = "Camera3D";
}

ModuleCamera3D::~ModuleCamera3D()
{
}

bool ModuleCamera3D::Init()
{
	cProps = CameraProperties::Instance();

	return true;
}


// -----------------------------------------------------------------
bool ModuleCamera3D::Start()
{
	bool ret = true;

	sProps = SceneProperties::Instance();

	return ret;
}

// -----------------------------------------------------------------
bool ModuleCamera3D::CleanUp()
{
	LOG(LOG_TYPE::ENGINE, "Cleaning camera");

	CameraProperties::Delete();

	return true;
}

// -----------------------------------------------------------------
void ModuleCamera3D::SceneCameraInput()
{
	GameObject* selectedGO = sProps->GetSelectedGO();
	ComponentTransform* selected = nullptr;
	if (selectedGO != nullptr) selected = selectedGO->GetComponent<ComponentTransform>(TRANSFORM);

	float3 empty = {0, 0, 0};
	float3 newPos(.0f, .0f, .0f);
	Quat lookingDir = Quat::identity;
	cProps->editorCamera.frustum.WorldMatrix().Decompose(empty, lookingDir, empty);

	// Mouse motion ----------------
	float dx = -app->input->GetMouseXMotion();
	float dy = -app->input->GetMouseYMotion();

	float deltaX = 0;
	float deltaY = 0;

	float sensitivity = 0.25f;

	float speed = 6.0f, zoomSpeed = 8.0f;
	if (app->input->GetKey(SDL_SCANCODE_LSHIFT) == KEY_REPEAT)
	{
		speed *= 2.0f, zoomSpeed *= 2.0f;
	}
	speed *= app->fps;
	zoomSpeed *= app->fps;

	// ZOOM-IN/ZOOM-OUT
	float mouseZ = app->input->GetMouseZ();
	if (mouseZ != 0)
	{
		newPos += cProps->editorCamera.frustum.front * zoomSpeed * mouseZ;
	}

	// WASD movement
	if (app->input->GetMouseButton(SDL_BUTTON_RIGHT) == KEY_REPEAT)
	{
		if (app->input->GetKey(SDL_SCANCODE_W) == KEY_REPEAT) newPos += cProps->editorCamera.frustum.front * speed;
		if (app->input->GetKey(SDL_SCANCODE_S) == KEY_REPEAT) newPos -= cProps->editorCamera.frustum.front * speed;

		if (app->input->GetKey(SDL_SCANCODE_A) == KEY_REPEAT) newPos -= cProps->editorCamera.frustum.WorldRight() * speed;
		if (app->input->GetKey(SDL_SCANCODE_D) == KEY_REPEAT) newPos += cProps->editorCamera.frustum.WorldRight() * speed;

		if (app->input->GetKey(SDL_SCANCODE_E) == KEY_REPEAT) newPos.y += speed;
		if (app->input->GetKey(SDL_SCANCODE_Q) == KEY_REPEAT) newPos.y -= speed;

		cProps->editorCamera.position -= cProps->editorCamera.reference;

		if (dx != 0)
		{
			deltaX = math::DegToRad((float)dx * sensitivity * 0.75f);

			Quat rotation = Quat::identity;
			rotation.SetFromAxisAngle(float3(.0f, 1.0f, .0f), deltaX);

			lookingDir = rotation * lookingDir;
		}

		if (dy != 0)
		{
			deltaY = math::DegToRad((float)dy * sensitivity * 0.75f);

			Quat rotation = Quat::identity;
			rotation.SetFromAxisAngle(float3(1.0f, .0f, .0f), deltaY);

			lookingDir = lookingDir * rotation;
		}

		float4x4 aux = cProps->editorCamera.frustum.WorldMatrix();
		aux.SetRotatePart(lookingDir.Normalized());
		cProps->editorCamera.frustum.SetWorldMatrix(aux.Float3x4Part());
	}

	// Orbit
	if (app->input->GetMouseButton(SDL_BUTTON_RIGHT) == KEY_REPEAT && (app->input->GetKey(SDL_SCANCODE_LALT) || app->input->GetKey(SDL_SCANCODE_RALT)) && selected != nullptr)
	{
		float3 center = selected->position;

		float distance = cProps->editorCamera.frustum.pos.Distance(center);

		if (dx != 0)
		{
			deltaX = (float)dx * sensitivity;

			Quat rotation = Quat::identity;
			rotation.SetFromAxisAngle(float3(.0f, 1.0f, .0f), deltaX * DEGTORAD);

			lookingDir = rotation * lookingDir;
		}

		if (dy != 0)
		{
			deltaY = (float)dy * sensitivity;

			Quat rotation = Quat::identity;
			rotation.SetFromAxisAngle(float3(1.0f, .0f, .0f), deltaY * DEGTORAD);

			lookingDir = lookingDir * rotation;
		}

		float4x4 aux = cProps->editorCamera.frustum.WorldMatrix();
		aux.SetRotatePart(lookingDir.Normalized());
		cProps->editorCamera.frustum.SetWorldMatrix(aux.Float3x4Part());

		cProps->editorCamera.frustum.pos = center + (cProps->editorCamera.frustum.front * -distance);
	}

	// Focus
	if (app->input->GetKey(SDL_SCANCODE_F) == KEY_DOWN && selected && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().WantTextInput)
	{
		if (sProps->focus) sProps->focus();
	}

	cProps->editorCamera.reference += newPos;
	cProps->editorCamera.frustum.pos += newPos;


	// Set GO float4x4 as scene camera
	if (app->input->GetKey(SDL_SCANCODE_G) == KEY_DOWN && selected && !ImGui::GetIO().KeyCtrl &&
		!ImGui::GetIO().WantTextInput && (!sProps->locked || !sProps->locked(selectedGO)))
	{
		selected->position = cProps->editorCamera.frustum.pos;
		float3 rot = cProps->editorCamera.frustum.WorldMatrix().ToEulerXYZ();
		selected->rotation = float3(math::RadToDeg(rot.x), math::RadToDeg(rot.y), math::RadToDeg(rot.z));
	}
}


#pragma region Save/Load Settings

void ModuleCamera3D::LoadSettingsData(pugi::xml_node& load)
{
}

void ModuleCamera3D::SaveSettingsData(pugi::xml_node& save)
{
}

#pragma endregion Save& Load of Settings