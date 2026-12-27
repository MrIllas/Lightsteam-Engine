#pragma once
#include "Component.h"

#include "MeshRenderer.h"
#include "MathGeoLib/include/Geometry/OBB.h"

#include <memory>

struct SkinInstance;
class Material;
class ResourceMesh;

class ComponentMeshRenderer : public Component
{
public:
	ComponentMeshRenderer(GameObject* owner, std::string uuid);
	~ComponentMeshRenderer() override;

	void Update() override;
	int skinIndex = -1;
	void PreparePose();
	const Meshe* VisualMesh();
	Graphics::Handle Geometry();
	Graphics::Handle Edges();
	bool Bounds(float4x4& pose, AABB& box, const float4x4* supplied = nullptr) const;

	void UpdateGUI() override;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	// Null when no material is assigned or its file is unavailable.
	std::shared_ptr<Material> GetSharedMaterial();
	// This renderer's own copy, created on first use. Other renderers keep the original.
	std::shared_ptr<Material> GetMaterial();
	void SetMaterial(std::shared_ptr<Material> next);
	void AssignMaterial(const std::string& id);
	// Asset UUID, or the ID of a material created by a script.
	const std::string& MaterialId() const { return materialId; }
	// Give this renderer the same private values as another one.
	void CopyMaterial(ComponentMeshRenderer& source);
	Debug_Normals Normals() const { return normals; }
	void SetNormals(Debug_Normals mode, float magnitude);

	ResourceMesh* Resource() const { return resource; }
	void SetResourceMesh(ResourceMesh* mesh);
	void AssignMesh(const std::string& id);

private:
	void SetNormalsString();
	void MeshDrop();

private:
	std::shared_ptr<SkinInstance> skin;
	AABB posedBounds;
	ResourceMesh* resource = nullptr;
	std::string missingMesh, missingModel;
	std::string materialId;
	std::shared_ptr<Material> material;
	uint64_t materialLookup = 0;
	// The material did not come from an asset, or it is a private copy.
	bool runtimeMaterial = false, ownsMaterial = false;
	Debug_Normals normals;
	std::string normalsString;

	float normalsMagnitude;
};
