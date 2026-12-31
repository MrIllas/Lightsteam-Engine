#include <iostream>
#include "Renderer.h"
#include <algorithm>
#include "Application.h"
#include "ModuleCamera3D.h"
#include "ModuleScene.h"
#include "ModuleInput.h"
#include "GameObject.h"
#include "ComponentTransform.h"
#include "Tools/MathGeoLibUtilities.h"

#include "MathGeoLib/include/Math/Quat.h"

#include "ImGui/imgui_internal.h"

#pragma region CameraProperties
CameraProperties::CameraProperties()
{
	editorCamera.sceneView = true;
	editorCamera.frustum.positiveZ = true;
	gameView.frustum.positiveZ = true;
}

ComponentCamera* CameraProperties::Main() const
{
	if (size_t(mainCameraId) >= gameCameras.size()) return nullptr;
	auto* c = gameCameras[mainCameraId];
	return c && c->Eligible() ? c : nullptr;
}

ComponentCamera* CameraProperties::Visible() const
{
	if (auto* camera = Main()) return camera;
	for (auto* camera : gameCameras)
	{
		if (camera->Eligible() && camera->camera.options.mode == CameraOptions::Mode::Always) return camera;
	}
	return nullptr;
}

// Scripts can query the last completed draw before Bind latches this frame.
bool CameraProperties::OwnsGameView(const ComponentCamera& camera) const
{
	if (boundToken) return boundToken == camera.token;
	return lastMainToken == camera.token && Visible() == &camera;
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
	auto* c = Visible();
	if (!c || size.x < 1 || size.y < 1)
	{
		if (lastMainToken) gameView.ResetExposure();
		gameView.picking.reset();
		gameView.probe.reset();
		gameView.shadowHistory.reset();
		gameView.ResetMotion();
		lastMainToken = 0;
		return false;
	}
	if (lastMainToken != c->token || boundScene != scene)
	{
		gameView.ResetExposure();
		gameView.probe.reset();
		gameView.shadowHistory.reset();
		gameView.ResetMotion();
		c->camera.ResetExposure();
		lastMainToken = c->token;
	}
	c->SyncTransform();
	c->camera.Fit(int(size.x), int(size.y));
	c->camera.TrackTurn(Graphics::FrameCount() + 1);
	gameView.CopyView(c->camera);
	// Only the live Game view consumes this camera's requests. Preview copies stay independent.
	gameView.picking = c->camera.picking;
	gameView.ResizeTarget(size);
	gameView.Fit(int(size.x), int(size.y));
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
float ModuleCamera3D::ClampFlySpeed(float speed)
{
	return std::clamp(speed, .1f, 1000.f);
}

bool ModuleCamera3D::AlignToView(ComponentTransform& transform, const Frustum& view)
{
	auto* owner = transform.owner;
	auto* parent = owner->parent ? owner->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
	float3 position = view.pos;
	// Frustum::WorldMatrix uses local -Z for the viewing direction.
	Quat rotation = Quat(view.WorldMatrix()) * Quat::RotateY(math::pi);
	if (parent)
	{
		// Camera orientation inherits rotation only. Position also inherits the parent's scale.
		const auto world = parent->GetWorldMatrix().Transposed();
		auto inverseBasis = world.Float3x3Part();
		if (!world.IsFinite() || !inverseBasis.Inverse(1e-8f)) return false;
		position = inverseBasis.Transform(view.pos - world.TranslatePart());
		rotation = parent->GetWorldRotation().Inverted() * rotation;
	}
	const float3 angles = MathGeoLibUtilities::ToEulerDegrees(rotation.Normalized());
	if (!position.IsFinite() || !angles.IsFinite()) return false;
	transform.position = position;
	transform.rotation = angles;
	return true;
}

void ModuleCamera3D::Navigate(Camera& camera, float height, const float3* pivot, bool locked, float& flySpeed)
{
	CameraLens& f = camera.frustum;
	const ImGuiIO& io = ImGui::GetIO();
	ModuleInput* input = app->input;
	const KEY_STATE right = input->GetMouseButton(SDL_BUTTON_RIGHT);
	const bool orbit = io.KeyAlt && pivot && !locked;
	float3 newPos = float3::zero;
	const float wheel = input->GetMouseZ();
	if (wheel && (right == KEY_DOWN || right == KEY_REPEAT) && !orbit)
	{
		flySpeed = ClampFlySpeed(flySpeed * powf(1.25f, wheel));
	}
	else if (wheel && f.type == OrthographicFrustum)
	{
		const float ratio = f.orthographicWidth / f.orthographicHeight;
		f.orthographicHeight = std::clamp(f.orthographicHeight * powf(.85f, wheel), .01f, 100000.f);
		f.orthographicWidth = f.orthographicHeight * ratio;
	}
	else if (wheel)
	{
		f.pos += f.front * (app->fps * (io.KeyShift ? 16.f : 8.f) * wheel);
	}
	if (io.MouseDown[2] && height > 0)
	{
		float distance = (camera.reference - f.pos).Dot(f.front);
		if (distance < .1f) distance = 10.f;
		const float extent = f.type == OrthographicFrustum ? f.orthographicHeight : 2 * distance * tanf(f.verticalFov * .5f);
		newPos += (f.up * io.MouseDelta.y - f.WorldRight() * io.MouseDelta.x) * (extent / height);
	}
	if (right == KEY_REPEAT)
	{
		const float speed = flySpeed * (io.KeyShift ? 2.f : 1.f) * (std::min)(io.DeltaTime, .1f);
		if (input->GetKey(SDL_SCANCODE_W) == KEY_REPEAT) newPos += f.front * speed;
		if (input->GetKey(SDL_SCANCODE_S) == KEY_REPEAT) newPos -= f.front * speed;
		if (input->GetKey(SDL_SCANCODE_A) == KEY_REPEAT) newPos -= f.WorldRight() * speed;
		if (input->GetKey(SDL_SCANCODE_D) == KEY_REPEAT) newPos += f.WorldRight() * speed;
		if (input->GetKey(SDL_SCANCODE_E) == KEY_REPEAT) newPos.y += speed;
		if (input->GetKey(SDL_SCANCODE_Q) == KEY_REPEAT) newPos.y -= speed;
		if (!locked && (input->GetMouseXMotion() || input->GetMouseYMotion()))
		{
			const float rate = math::DegToRad(orbit ? .25f : .1875f);
			const Quat q = Quat::RotateY(input->GetMouseXMotion() * rate) * Quat(f.WorldMatrix()) *
				Quat::RotateX(-input->GetMouseYMotion() * rate);
			f.front = q.Transform(-float3::unitZ);
			f.up = q.Transform(float3::unitY);
			if (orbit)
			{
				camera.reference = *pivot;
				f.pos = camera.reference - f.front * f.pos.Distance(camera.reference);
			}
			else
			{
				const float distance = f.pos.Distance(camera.reference);
				camera.reference = f.pos + f.front * (distance < .1f ? 10.f : distance);
			}
		}
	}
	camera.reference += newPos;
	f.pos += newPos;
}

void ModuleCamera3D::SceneCameraInput(bool locked, float& flySpeed)
{
	Camera& camera = cProps->editorCamera;
	CameraLens& f = camera.frustum;
	const ImGuiIO& io = ImGui::GetIO();
	ModuleInput* input = app->input;
	GameObject* selectedGO = sProps->GetSelectedGO();
	ComponentTransform* selected = selectedGO ? selectedGO->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
	const float3 pivot = selected ? selected->GetWorldMatrix().Transposed().TranslatePart() : float3::zero;
	Navigate(camera, camera.renderer ? camera.renderer->size.y : 0, selected ? &pivot : nullptr, locked, flySpeed);

	// Focus
	if (input->GetKey(SDL_SCANCODE_F) == KEY_DOWN && selectedGO && !io.KeyCtrl && !io.WantTextInput)
	{
		if (sProps->focus) sProps->focus();
	}

	if (input->GetKey(SDL_SCANCODE_G) == KEY_DOWN && selected && !io.KeyCtrl &&
		!io.WantTextInput && (!sProps->locked || !sProps->locked(selectedGO)))
	{
		if (!AlignToView(*selected, f))
		{
			LOG(LOG_TYPE::ATTENTION, "Cannot align %s to the Scene view. Check the parent scale.", selectedGO->name.c_str());
		}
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
