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

	void Render(Shader* shader, Shader* debugShader, Camera* camera, bool game);

	/*MeshRenderer* GetMesh();*/
	void SetResourceMesh(ResourceMesh* mesh);

	OBB& GetOBB() { return obb; }
	AABB& GetAABB() { return aabb; }

private:
	void SetNormalsString();
	void MeshDrop();

private:
	ResourceMesh* resource = nullptr;
	OBB obb;
	AABB aabb;

	CameraProperties* camInstance = nullptr;

	Debug_Normals normals;
	std::string normalsString;

	float normalsMagnitude;
};

