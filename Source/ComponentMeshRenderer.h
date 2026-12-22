#pragma once
#include "Component.h"

#include "MeshRenderer.h"
#include "MathGeoLib/include/Geometry/OBB.h"

struct CameraProperties;

class Shader;
class Camera;
class ResourceMesh;

class ComponentMeshRenderer : public Component
{
public:
	ComponentMeshRenderer(GameObject* owner, std::string uuid);
	~ComponentMeshRenderer() override;

	void Update() override;

	void UpdateGUI() override;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	void Render(Shader* shader, Shader* debugShader, Camera* camera, bool game, const float4x4* pose = nullptr);

	ResourceMesh* Resource() const { return resource; }
	void SetResourceMesh(ResourceMesh* mesh);
	void AssignMesh(const std::string& id);

	OBB& GetOBB() { return obb; }
	AABB& GetAABB() { return aabb; }

private:
	void SetNormalsString();
	void MeshDrop();

private:
	ResourceMesh* resource = nullptr;
	std::string missingMesh, missingModel;
	OBB obb;
	AABB aabb;

	CameraProperties* camInstance = nullptr;

	Debug_Normals normals;
	std::string normalsString;

	float normalsMagnitude;
};

