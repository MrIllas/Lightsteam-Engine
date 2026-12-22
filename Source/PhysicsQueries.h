#pragma once
#include "Component.h"
#include "ScriptAPI.h"
#include <vector>

struct QueryCollider {
    std::string instanceId, shape;
    bool enabled = true, trigger = false;
    float3 center = {0,0,0}, size = {1,1,1};
    float radius = .5f, height = 2;
    int direction = 1;
};

void to_json(nlohmann::ordered_json&, const QueryCollider&);
void from_json(const nlohmann::ordered_json&, QueryCollider&);

class ComponentColliders final : public Component {
public:
    ComponentColliders(GameObject* owner, std::string id) : Component(owner,id) { type = COLLIDERS; }
    std::vector<QueryCollider> entries;
    void UpdateGUI() override;
private:
    nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override {
        data.data["Entries"] = entries;
        return data.data;
    }
    void LoadUnique(nlohmann::JsonData data) override { data.data.at("Entries").get_to(entries); }
};

namespace PhysicsQueries {
    void invalidate();
    int cast(GameObject* root, const Scripts::RayQuery&, const Scripts::RayResult** results);
    inline constexpr const char* shapes[] = {"BoxCollider", "SphereCollider", "CapsuleCollider", "MeshCollider"};
    QueryCollider& add(GameObject*, const std::string& shape);
    void primitive(GameObject*, const std::string& name);
    bool process(const nlohmann::ordered_json&, nlohmann::ordered_json& result, GameObject* root, GameObject* owner);
}
