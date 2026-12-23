#pragma once
#include "Component.h"

#include "MeshRenderer.h"
#include "MathGeoLib/include/Geometry/OBB.h"

struct CameraProperties;

class Shader;
struct CameraMatrices;
class ResourceMesh;

class ComponentMeshRenderer : public Component
{
public:
	ComponentMeshRenderer(GameObject* owner, std::string uuid);
	~ComponentMeshRenderer() override;

	void Update() override;
    bool Bounds(float4x4& pose, AABB& box, const float4x4* supplied=nullptr) const;

	void UpdateGUI() override;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	void Render(Shader* shader, Shader* debugShader, const CameraMatrices& camera, bool game, const float4x4* pose = nullptr);

	ResourceMesh* Resource() const { return resource; }
	void SetResourceMesh(ResourceMesh* mesh);
	void AssignMesh(const std::string& id);

private:
	void SetNormalsString();
	void MeshDrop();

private:
	ResourceMesh* resource = nullptr;
	std::string missingMesh, missingModel;
	Debug_Normals normals;
	std::string normalsString;

	float normalsMagnitude;
};

