#pragma once
#include "Component.h"
#include <vector>

struct Meshe;

// One collider of an object. Sizes are in metres before the object's scale.
struct ColliderSettings
{
	std::string instanceId, shape;
	bool enabled = true, trigger = false;
	float friction = 0.6f, bounciness = 0;
	float3 center = {0, 0, 0}, size = {1, 1, 1};
	float radius = .5f, height = 2;
	int direction = 1;
	// Mesh colliders only. Moving bodies always collide with the convex hull.
	bool convex = false;

	// Every setting the shape uses, including the ones that scenes leave out at their default.
	nlohmann::ordered_json Describe() const;
	// Checks every setting before changing anything. Rejects names that the shape does not use.
	void Update(const nlohmann::ordered_json& values);
	bool operator==(const ColliderSettings& other) const;
};

void to_json(nlohmann::ordered_json&, const ColliderSettings&);
void from_json(const nlohmann::ordered_json&, ColliderSettings&);

class ComponentColliders final : public Component
{
public:
	ComponentColliders(GameObject* owner, std::string id);

	void UpdateGUI() override;

	static constexpr const char* shapes[] = {"BoxCollider", "SphereCollider", "CapsuleCollider", "MeshCollider"};
	static bool IsShape(const std::string& name);
	// Adds the Transform and the collider group when they are missing.
	static ColliderSettings& Add(GameObject* object, const std::string& shape);
	// Fit a collider to one of the built-in primitive meshes.
	static void AddPrimitive(GameObject* object, const std::string& primitive);
	// The mesh that a mesh collider on this object uses.
	static const Meshe* MeshOf(GameObject* object);

	using Entries = std::vector<ColliderSettings>;
	Entries entries;

private:
	nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override;
	void LoadUnique(nlohmann::JsonData data) override;
};
