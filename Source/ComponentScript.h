#pragma once
#include "Component.h"

struct ScriptEntry {
    std::string instanceId, assetId, className;
    bool enabled = true;
    nlohmann::ordered_json fields = nlohmann::ordered_json::object();
    NLOHMANN_DEFINE_TYPE_INTRUSIVE(ScriptEntry, instanceId, assetId, className, enabled, fields)
};

class ComponentScript final : public Component {
public:
    ComponentScript(GameObject* owner, std::string id) : Component(owner, id) { type = SCRIPT; }
    std::vector<ScriptEntry> entries;
private:
    nlohmann::ordered_json SaveUnique(nlohmann::JsonData data) override {
        data.data["Entries"] = entries;
        return data.data;
    }
    void LoadUnique(nlohmann::JsonData data) override { data.data.at("Entries").get_to(entries); }
};
