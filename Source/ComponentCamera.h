#pragma once
#include "Component.h"

#include "Camera.h"

struct CameraProperties;
class ComponentCamera : public Component
{
public:
	ComponentCamera(GameObject* owner, std::string uuid);
	~ComponentCamera() override;

	void Init() override;
	void Update() override;
	void SyncTransform();
	void ApplyIsometricPreset();

	void UpdateGUI() override;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	Camera camera;

	bool isMainCamera;
	uint64_t token = 0;
	bool Eligible() const;
	bool ActiveInScene() const;
	void MakeMain();
	void ApplySettings(const nlohmann::ordered_json& data);

private:
	CameraProperties* camInstance = nullptr;
	int numOfMeshes;
};
