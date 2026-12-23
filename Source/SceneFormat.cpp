#include "SceneFormat.h"
#include "Component.h"
#include "GameObject.h"
#include "PhysicsQueries.h"
#include "Prefabs.h"
#include "LSUUID.h"
#include <map>
#include <set>
#include <stdexcept>

void SceneFormat::validate(const nlohmann::ordered_json& scene, bool requireCamera)
{
    auto& objects = scene.at("GameObjects");
    if (!objects.is_array() || objects.empty()) throw std::runtime_error("Empty scene.");
    std::set<std::string> ids;
    std::set<std::string> instances;
    int cameras = 0;
    std::set<std::string> inactive;
    for (const auto& object : objects) {
        auto id = object.at("UUID").get<std::string>();
        auto name = object.at("Name").get<std::string>();
        if (object.contains("Layer") && (!object.at("Layer").is_number_integer() ||
            object.at("Layer") < 0 || object.at("Layer") > 31))
            throw std::runtime_error(name + " has an invalid layer.");
        if (ids.empty() ? object.contains("Parent_UUID") : !ids.contains(object.value("Parent_UUID", "")))
            throw std::runtime_error(name + " has an invalid parent.");
        if (id.empty() || !ids.insert(id).second) throw std::runtime_error("Duplicate or empty object UUID on " + name);
        if (!object.value("Active",true) || inactive.contains(object.value("Parent_UUID",""))) inactive.insert(id);
        auto& components = object.at("Components");
        if (!components.is_array()) throw std::runtime_error(name + " has invalid components.");
        std::set<int> types;
        for (auto& component : components) {
            int type = component.at("Type");
            if (type <= NONE || type >= LAST || !types.insert(type).second)
                throw std::runtime_error(name + " has a duplicate or unknown component.");
            if (type == COLLIDERS) {
                if (!component.at("Entries").is_array()) throw std::runtime_error("Invalid colliders on " + name);
                for (auto& entry : component.at("Entries")) {
                    auto shape = entry.get<QueryCollider>();
                    if (shape.instanceId.empty() || !instances.insert(shape.instanceId).second)
                        throw std::runtime_error("Duplicate or empty collider ID on " + name);
                }
            }
            if (type == SCRIPT) {
                if (!component.at("Entries").is_array()) throw std::runtime_error("Invalid scripts on " + name);
                for (auto& entry : component.at("Entries")) {
                    auto key = entry.at("instanceId").get<std::string>();
                    if (key.empty() || !instances.insert(key).second || !entry.at("fields").is_object() ||
                        !entry.at("enabled").is_boolean() || !entry.at("className").is_string() || !entry.at("assetId").is_string())
                        throw std::runtime_error("Invalid script entry on " + name);
                }
            }
            if (type == CAMERA && component.value("Main_camera", false)) {
                if (requireCamera && (inactive.contains(id) || !component.value("Active", false)))
                    throw std::runtime_error(name + " is the main camera but is disabled.");
                ++cameras;
            }
            if (type == TRANSFORM) {
                for (auto key : {"Position", "Rotation", "Scale"}) {
                    auto& v = component.at(key);
                    if (!v.is_array() || v.size() != 3 || !v[0].is_number() || !v[1].is_number() || !v[2].is_number())
                        throw std::runtime_error(name + " has an invalid " + key + ".");
                }
            }
        }
        if ((types.contains(CAMERA) || types.contains(MESH_RENDERER) || types.contains(COLLIDERS)) && !types.contains(TRANSFORM))
            throw std::runtime_error(name + " needs a transform.");
    }
    if (requireCamera && cameras != 1) throw std::runtime_error("Select exactly one active main camera.");
}

std::unique_ptr<GameObject> SceneFormat::instantiate(const nlohmann::ordered_json& objects, bool instance)
{
    // Resolve parent references by the serialized ID even when assigning new instance IDs.
    std::map<std::string, GameObject*> byId;
    std::unique_ptr<GameObject> root;
    std::map<std::string,std::string> fresh;
    if (instance) for (auto& o : objects) {
        fresh[o.at("UUID")] = LS_UUID::Generate();
        for (auto& c : o.at("Components")) {
            if (c.contains("UUID")) fresh[c.at("UUID")] = LS_UUID::Generate();
            if (c.at("Type")==SCRIPT || c.at("Type")==COLLIDERS)
                for (auto& e : c.at("Entries")) fresh[e.at("instanceId")] = LS_UUID::Generate();
        }
    }
    for (auto& object : objects) {
        auto node = std::make_unique<GameObject>("", false);
        nlohmann::JsonData data;
        data.data = object;
        if (instance) for (auto& c : data.data["Components"]) {
            c["UUID"] = c.contains("UUID") ? fresh.at(c.at("UUID")) : LS_UUID::Generate();
            if (c.at("Type")!=SCRIPT && c.at("Type")!=COLLIDERS) continue;
            for (auto& e : c["Entries"]) {
                e["instanceId"] = fresh.at(e.at("instanceId"));
                if (c.at("Type")==COLLIDERS) continue;
                auto remap = [&](auto& self, auto& v) -> void {
                    if (v.is_array()) for (auto& item : v) self(self,item);
                    if (v.is_string() && fresh.contains(v)) v = fresh.at(v);
                };
                for (auto& field : e["fields"])
                    if (field.value("reference",false)) remap(remap,field["value"]);
            }
        }
        if (instance) Prefabs::remapLink(data.data,fresh);
        node->Load(data);
        byId.emplace(node->uuid, node.get());
        if (instance) node->uuid = fresh.at(node->uuid);
        if (!root) root = std::move(node);
        else {
            byId.at(data.GetString("Parent_UUID"))->AddChildren(node.get());
            node.release();
        }
    }
    return root;
}
