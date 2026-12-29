#pragma once
#include "Component.h"

#include "MeshRenderer.h"
#include "Material.h"
#include "MathGeoLib/include/Geometry/OBB.h"

#include <memory>
#include "Pipelines/Polyx/PolyxSettings.h"
#include <map>
#include <span>

struct SkinInstance;
class ComponentAnimator;
class Material;
class ResourceMesh;

class ComponentMeshRenderer : public Component
{
public:
	ComponentMeshRenderer(GameObject* owner, std::string uuid);
	~ComponentMeshRenderer() override;

	void Update() override;
	int skinIndex = -1;
	int sortingLayer = 0;
	int sortingOrder = 0;
	int ink = 0;
	PolyxMeshSettings polyx;
	bool castShadows = true;
	bool receiveShadows = true;
	std::unique_ptr<class BakedSurface> lightmap;
	MaterialProperties properties;
	void SetRenderOptions(const nlohmann::ordered_json& data);
	void PreparePose();
	const Meshe* VisualMesh();
	SkinInstance* HeldPose(int rate, AABB& bounds);
	Graphics::Handle Geometry(SkinInstance* visualPose = nullptr);
	Graphics::Handle Edges(SkinInstance* visualPose = nullptr);
	bool Bounds(float4x4& pose, AABB& box, const float4x4* supplied = nullptr) const;

	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;

	// Null when no material is assigned or its file is unavailable.
	std::shared_ptr<Material> GetSharedMaterial();
	MaterialSlot& Slot() { return slot; }
	bool UsesVertexColor(const Material* source) const;
	// Read a material role as this renderer draws it, including named overrides.
	template<class T>
	T Property(const Material* source, std::string_view semantic, T fallback) const
	{
		if (!source) return fallback;
		const auto* property = source->FindSemantic(semantic);
		if (!property) return fallback;
		const auto own = properties.values.find(property->name);
		const auto shared = source->Values().find(property->name);
		const ShaderValue* stored = &property->initial;
		if (shared != source->Values().end() && ShaderValues::Accepts(property->type, shared->second))
			stored = &shared->second;
		if (own != properties.values.end())
		{
			if (ShaderValues::Accepts(property->type, own->second)) stored = &own->second;
		}
		if (const auto* value = std::get_if<T>(stored)) return *value;
		if constexpr (std::is_same_v<T, float>)
		{
			if (auto* integer = std::get_if<int>(stored)) return float(*integer);
		}
		return fallback;
	}
	// This renderer's own copy, created on first use. Other renderers keep the original.
	std::shared_ptr<Material> GetMaterial();
	void SetMaterial(std::shared_ptr<Material> next);
	void AssignMaterial(const std::string& id);
	// Asset UUID, or the ID of a material created by a script.
	const std::string& MaterialId() const { return slot.MaterialId(); }
	// Give this renderer the same private values as another one.
	void CopyMaterial(ComponentMeshRenderer& source);
	Debug_Normals Normals() const { return normals; }
	void SetNormals(Debug_Normals mode, float magnitude);

	ResourceMesh* Resource() const { return resource; }
	void SetResourceMesh(ResourceMesh* mesh);
	void AssignMesh(const std::string& id);
	bool HasLods() const { return skinIndex < 0 && !lods.empty(); }
	nlohmann::ordered_json Lods() const;
	void SetLods(const nlohmann::ordered_json& levels);
	MeshRenderer* SelectLod(float pixels, size_t& level) const;

private:
	friend class Renderer;
	static void PreparePoses(std::span<ComponentMeshRenderer* const> meshes);
	struct Lod
	{
		float pixels;
		std::string mesh;
		uint64_t serial = 0;
	};
	std::vector<Lod> lods;
	void ReleaseLods();
	ComponentAnimator* ResolveSkin(ComponentAnimator* previous);
	void UpdateSkin(const ComponentAnimator& animator);

private:
	std::shared_ptr<SkinInstance> skin;
	std::map<int, std::shared_ptr<SkinInstance>> heldSkins;
	AABB posedBounds;
	ResourceMesh* resource = nullptr;
	std::string missingMesh, missingModel;
	MaterialSlot slot;
	Debug_Normals normals;

	float normalsMagnitude;
};
