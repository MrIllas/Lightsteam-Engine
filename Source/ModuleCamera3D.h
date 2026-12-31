#ifndef __MODULECAMERA3D_H__
#define __MODULECAMERA3D_H__

#include "Module.h"
#include "Globals.h"

#include "ComponentCamera.h"
#include <vector>

struct CameraProperties
{
public:
	Camera editorCamera;
	Camera gameView;
	uint64_t boundToken = 0, boundScene = 0;
	ComponentCamera* Main() const;
	// The main camera, or the first one set to always render.
	ComponentCamera* Visible() const;
	bool Bound(uint64_t scene) const;
	bool OwnsGameView(const ComponentCamera& camera) const;
	bool Bind(uint64_t scene, float2 size);

	std::vector<ComponentCamera*> gameCameras;
	int mainCameraId = -1;

	CameraProperties();

	static CameraProperties* Instance();

	static void Delete();

private:
	uint64_t lastMainToken = 0;
	static CameraProperties* cProps;
};

struct SceneProperties;
class ComponentTransform;

class ModuleCamera3D : public Module
{
public:
	ModuleCamera3D(Application* app, bool startEnabled = true);
	~ModuleCamera3D();

	bool Init() override;
	bool Start();
	bool CleanUp();

	static float ClampFlySpeed(float speed);
	static bool AlignToView(ComponentTransform& transform, const Frustum& view);
	void SceneCameraInput(bool locked, float& flySpeed);
	// The mouse and keyboard controls of the Scene, for any camera in a view with this height.
	// Alt and the right mouse button turn it around the pivot, if there is one.
	void Navigate(Camera& camera, float height, const float3* pivot, bool locked, float& flySpeed);

	void SaveSettingsData(pugi::xml_node& save) override;

	void LoadSettingsData(pugi::xml_node& load) override;

private:
	CameraProperties* cProps = nullptr;
	SceneProperties* sProps = nullptr;
};

#endif // !__MODULECAMERA3D_H__
