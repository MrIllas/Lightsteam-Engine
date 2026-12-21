#pragma once
#include "Component.h"

#include "Camera.h"

struct CameraProperties;
struct DebugMesh;
class ComponentCamera : public Component
{
public:
	ComponentCamera(GameObject* owner, std::string uuid);
	~ComponentCamera() override;

	void Init() override;
	void Update() override;
	void SyncTransform();
	
	void UpdateGUI() override;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

private:
	void SetFustrumBox();

public:
	Camera camera;

	bool isMainCamera;

private:
	CameraProperties* camInstance = nullptr;
	int numOfMeshes;

	DebugMesh* frustumMesh = nullptr;
};

