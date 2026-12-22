#include "Prefabs.h"
#include "GameObject.h"
#include "ScriptRuntime.h"
#include "ModuleResources.h"
#include "GameConfig.h"
#include "SceneFormat.h"
#include "Component.h"
#include "LSUUID.h"
#include <algorithm>
#include <set>
#include <stdexcept>

namespace Prefabs {
namespace {
using Keys = std::set<std::string>;

void check(bool valid, const std::string& message)
{
    if (!valid) throw std::runtime_error(message);
}

template<class Visit>
void identities(const Json& rows, Visit visit)
{
    for (auto& row : rows) {
        visit(row.at("UUID"));
        for (auto& component : row.at("Components")) {
            visit(component.at("UUID"));
            if (component.contains("Entries"))
                for (auto& entry : component.at("Entries")) visit(entry.at("instanceId"));
        }
    }
}

template<class Row, class Visit>
void references(Row& row, Visit visit)
{
    auto recurse = [&](auto& self, auto& v) -> void {
        if (v.is_array()) for (auto& item : v) self(self,item);
        if (v.is_string() && v != "") visit(v);
    };
    for (auto& component : row.at("Components")) if (component.at("Type") == SCRIPT)
        for (auto& entry : component.at("Entries"))
            for (auto& field : entry.at("fields"))
                if (field.value("reference",false)) recurse(recurse,field.at("value"));
}

void remap(Json& rows, const Ids& ids)
{
    auto change = [&](Json& value) {
        auto it = ids.find(value.get<std::string>());
        if (it != ids.end()) value = it->second;
    };
    for (auto& row : rows) {
        change(row.at("UUID"));
        if (row.contains("Parent_UUID")) change(row.at("Parent_UUID"));
        for (auto& c : row.at("Components")) {
            change(c.at("UUID"));
            if (c.contains("Entries")) for (auto& e : c.at("Entries")) change(e.at("instanceId"));
        }
        references(row,change);
        remapLink(row,ids);
    }
}

// Added children of a nested prefab need the same ID each time its containing
// asset is read, even before that asset has been opened and saved again.
std::string childId(const std::string& root, const std::string& source)
{
    uint64_t a = 14695981039346656037ull;
    uint64_t b = 1099511628211ull;
    for (unsigned char c : root + "/" + source) {
        a = (a ^ c) * 1099511628211ull;
        b = (b ^ (a >> 32) ^ c) * 1099511628211ull;
    }
    std::string id;
    for (auto n : {a,b}) for (int i=0; i<16; ++i) {
        if (id.size()==8 || id.size()==13 || id.size()==18 || id.size()==23) id += '-';
        id += "0123456789abcdef"[n & 15];
        n >>= 4;
    }
    return id;
}

Json localized(Json& link, const Json& source, const std::string& parent, const std::string& root)
{
    Ids ids = link.at("Ids").get<Ids>();
    ids[source.at(0).at("UUID")] = root;
    identities(source,[&](const std::string& key) {
        if (!ids.contains(key)) ids[key] = childId(root,key);
    });
    Json rows = source;
    remap(rows,ids);
    if (!parent.empty()) rows.at(0)["Parent_UUID"] = parent;
    link["Ids"] = ids;
    return rows;
}

Json keyed(const Json& list, const char* field)
{
    Json values = Json::object();
    for (auto& value : list) {
        auto& id = value.at(field);
        auto key = id.is_string() ? id.get<std::string>() : id.dump();
        check(!values.contains(key),"Duplicate prefab key " + key);
        values[key] = value;
    }
    return values;
}

Json unkey(const Json& values)
{
    Json list = Json::array();
    for (auto& value : values) list.push_back(value);
    return list;
}

Json get(const Json& fields, const std::string& key)
{
    return fields.contains(key) ? fields.at(key) : Json{};
}

// A missing local property is an override only when it existed in the last
// source snapshot. Arrays of components and entries are keyed before merging.
Json merge(const Json& base, const Json& local, const Json& incoming)
{
    if (local == base) return incoming;
    if (incoming == base || local == incoming) return local;
    if (!local.is_object() || !incoming.is_object() || !base.is_object()) return local;
    Json result = incoming;
    for (auto& [key,old] : base.items()) if (!local.contains(key)) result.erase(key);
    for (auto& [key,value] : local.items()) {
        auto old = get(base,key);
        if (!incoming.contains(key)) {
            if (old != value) result[key] = value;
        } else if (old != value) {
            result[key] = merge(old,value,incoming.at(key));
        }
    }
    return result;
}

void update(Json& rows, const std::string& root, const Json& source)
{
    auto local = subtree(rows,root);
    auto& head = local.at(0);
    auto link = head.at("Prefab");
    head.erase("Prefab");
    const auto parent = head.value("Parent_UUID","");
    auto before = properties(localized(link,link.at("Base"),parent,root));
    auto now = properties(local);
    auto next = properties(localized(link,source,parent,root));
    auto incoming = next;
    Keys referenced;
    for (auto& row : rows) references(row,[&](const std::string& id){ referenced.insert(id); });

    // Keep an edited or referenced descendant and its parent chain if a
    // source edit removes that branch. Unmodified siblings may still go.
    Keys keep;
    for (auto& [id,row] : now.items()) {
        bool modified = !before.contains(id) || before.at(id)!=row;
        bool used = referenced.contains(id);
        for (auto& c : row.at("Components")) {
            used |= referenced.contains(c.at("UUID").get<std::string>());
            if (c.contains("Entries")) for (auto& entry : c.at("Entries"))
                used |= referenced.contains(entry.at("instanceId").get<std::string>());
        }
        if (!modified && !used) continue;
        for (auto n = id; now.contains(n) && keep.insert(n).second; n = now.at(n).value("Parent_UUID","")) {}
    }
    for (auto& [id,old] : before.items()) {
        if (!now.contains(id)) next.erase(id);
        else if (!incoming.contains(id)) {
            if (keep.contains(id)) {
                next[id] = now.at(id);
                link["Warning"] = "Source removed an edited or referenced object. Kept it as a local override.";
            }
        } else next[id] = merge(old,now.at(id),incoming.at(id));
    }
    for (auto& [id,row] : now.items()) if (!before.contains(id)) next[id] = row;

    // A deleted inherited branch suppresses later additions under that branch.
    for (auto& [id,row] : incoming.items())
        if (!now.contains(id) && id!=root && !next.contains(row.value("Parent_UUID",""))) next.erase(id);

    link["Base"] = source;
    link.erase("Missing");
    next.at(root)["Prefab"] = std::move(link);
    replace(rows,root,hierarchy(std::move(next),root));
}

class Resolver {
    const Reader& readAsset;
    Keys stack;
    std::map<std::string,Json> cache;
public:
    explicit Resolver(const Reader& reader) : readAsset(reader) {}

    const Json& asset(const std::string& id)
    {
        if (auto it=cache.find(id); it!=cache.end()) return it->second;
        check(stack.insert(id).second,"Circular prefab dependency: " + id);
        auto rows = readAsset(id);
        validate(rows);
        refreshLinks(rows,true);
        validate(rows);
        stack.erase(id);
        return cache.emplace(id,std::move(rows)).first->second;
    }

    void refreshLinks(Json& rows, bool strict)
    {
        std::vector<std::string> roots;
        for (auto& row : rows) if (row.contains("Prefab")) roots.push_back(row.at("UUID"));
        for (auto& root : roots) {
            auto pos = std::ranges::find_if(rows,[&](auto& r){return r.at("UUID")==root;});
            if (pos == rows.end() || !pos->contains("Prefab")) continue;
            try {
                auto& link = pos->at("Prefab");
                check(link.at("Ids").is_object() && link.at("Base").is_array() && !link.at("Base").empty(),
                    "Invalid prefab instance metadata on " + root);
                auto id = link.at("Asset").get<std::string>();
                auto& source = asset(id);
                if (link.at("Base") != source) update(rows,root,source);
                else (*pos)["Prefab"].erase("Missing");
            } catch (const std::exception& e) {
                if (strict || !pos->at("Prefab").is_object()) throw;
                stack.clear();
                (*pos)["Prefab"]["Missing"] = e.what();
            }
        }
    }
};
}

void remapLink(Json& row, const Ids& ids)
{
    if (!row.contains("Prefab")) return;
    auto root = row.at("UUID").get<std::string>();
    if (ids.contains(root)) root = ids.at(root);
    for (auto& [key,value] : row.at("Prefab").at("Ids").items()) {
        auto it = ids.find(value.get<std::string>());
        value = it!=ids.end() ? it->second : childId(root,key);
    }
}

void detach(GameObject* object, GameObject* newParent)
{
    Keys moved;
    for (auto* p=object->parent; p; p=p->parent) {
        if (!p->prefab.contains("Ids")) continue;
        bool inside=false;
        for (auto* q=newParent; q; q=q->parent) if (q==p) {inside=true; break;}
        if (inside) break;
        if (moved.empty())
            identities(Scripts::snapshot(object),[&](const std::string& id){moved.insert(id);});
        for (auto& id : p->prefab.at("Ids"))
            if (moved.contains(id.get<std::string>())) id = LS_UUID::Generate();
    }
}

void validate(const Json& rows)
{
    SceneFormat::validate({{"GameObjects",rows}},false);
    check(!rows.at(0).contains("Prefab"),"A prefab root cannot link to another prefab. Unpack it first.");
    Keys owned;
    identities(rows,[&](const std::string& key) {
        check(!key.empty() && owned.insert(key).second,"Duplicate prefab identifier: "+key);
    });
    for (auto& row : rows) references(row,[&](const std::string& id) {
        check(owned.contains(id),row.value("Name","")+" references an object outside this prefab ("+id+"). Clear or reassign that field first.");
    });
}

void stripLinks(Json& rows)
{
    for (auto& row : rows) row.erase("Prefab");
}

Json read(const std::string& id)
{
    auto* resource = ResourceProperties::Instance()->Find<Resource>(id.c_str());
    check(resource && resource->GetType()==RESOURCE_TYPE::PREFAB,"Missing prefab "+id);
    auto file = resource->GetAssetsFile();
    auto data = file.empty() ? GameFiles::load(resource->GetProjectFile()) :
        GameFiles::read(std::filesystem::path(reinterpret_cast<const char8_t*>(file.c_str())));
    return Json::parse(data).at("GameObjects");
}

Json resolve(const std::string& id, const Reader& reader)
{
    return Resolver(reader).asset(id);
}

Json load(const std::string& id)
{
    auto rows = resolve(id);
    stripLinks(rows);
    return rows;
}

void refresh(Json& scene, bool strict, const Reader& reader)
{
    Resolver(reader).refreshLinks(scene,strict);
}

Json instance(const std::string& id, const Json& source, const std::string& parent)
{
    Json link = {{"Asset",id},{"Base",source},{"Ids",Json::object()}};
    auto rows = localized(link,source,parent,LS_UUID::Generate());
    rows.at(0)["Prefab"] = std::move(link);
    return rows;
}

Json baseline(const Json& root)
{
    auto link = root.at("Prefab");
    return localized(link,link.at("Base"),root.value("Parent_UUID",""),root.at("UUID"));
}

Json sourceFor(Json& local)
{
    auto& root = local.at(0);
    auto link = root.contains("Prefab") ? root.at("Prefab") : Json{{"Ids",Json::object()}};
    Ids inverse, ids;
    for (auto& [key,value] : link.at("Ids").items()) inverse[value.get<std::string>()] = key;
    identities(local,[&](const std::string& id) {
        if (!inverse.contains(id)) inverse[id] = LS_UUID::Generate();
        ids[inverse[id]] = id;
    });
    Json source = local;
    source.at(0).erase("Parent_UUID");
    source.at(0).erase("Prefab");
    for (auto& row : source) for (auto& c : row.at("Components"))
        if (c.at("Type")==CAMERA) c["Main_camera"] = false;
    remap(source,inverse);
    validate(source);
    link["Base"] = source;
    link["Ids"] = ids;
    link.erase("Missing");
    link.erase("Warning");
    root["Prefab"] = std::move(link);
    return source;
}

Json subtree(const Json& rows, const std::string& root)
{
    Json result = Json::array();
    Keys ids{root};
    for (auto& row : rows) if (row.at("UUID")==root || ids.contains(row.value("Parent_UUID",""))) {
        ids.insert(row.at("UUID"));
        result.push_back(row);
    }
    check(!result.empty(),"Missing prefab instance "+root);
    return result;
}

void replace(Json& rows, const std::string& root, const Json& replacement)
{
    auto branch = subtree(rows,root);
    Keys ids;
    for (auto& item : branch) ids.insert(item.at("UUID"));
    Json result = Json::array();
    for (auto& row : rows) {
        if (row.at("UUID")==root) for (auto& item : replacement) result.push_back(item);
        else if (!ids.contains(row.at("UUID").get<std::string>())) result.push_back(row);
    }
    SceneFormat::validate({{"GameObjects",result}},false);
    rows = std::move(result);
}

Json properties(Json rows)
{
    for (auto& row : rows) {
        for (auto& c : row.at("Components"))
            if (c.contains("Entries")) c["Entries"] = keyed(c.at("Entries"),"instanceId");
        row["Components"] = keyed(row.at("Components"),"Type");
    }
    return keyed(rows,"UUID");
}

Json hierarchy(Json fields, const std::string& root)
{
    std::map<std::string,std::vector<std::string>> children;
    for (auto& [id,row] : fields.items()) if (id!=root) children[row.at("Parent_UUID")].push_back(id);
    Json result = Json::array();
    auto visit = [&](auto& self, const std::string& id) -> void {
        auto& row = fields.at(id);
        row["Components"] = unkey(row.at("Components"));
        for (auto& c : row.at("Components"))
            if (c.contains("Entries")) c["Entries"] = unkey(c.at("Entries"));
        result.push_back(row);
        for (auto& child : children[id]) self(self,child);
    };
    visit(visit,root);
    check(result.size()==fields.size(),"Cannot merge prefab changes. A locally changed parent is missing or cyclic.");
    return result;
}
}
