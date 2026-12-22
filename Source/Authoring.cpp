#include "Globals.h"
#include "Authoring.h"
#include "PlayerAPI.h"
#include "PhysicsQueries.h"
#include <set>
#include "Application.h"
#include "ComponentScript.h"
#include "GameBuilder.h"
#include "GameObject.h"
#include "GameTime.h"
#include "LSUUID.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "SceneFormat.h"
#include <algorithm>
#include <cmath>

namespace Authoring {
namespace {
Result error(std::string code,std::string text,std::string id={},std::string field={})
{
    return {false,{{"code",code},{"message",text},{"instanceId",id},{"field",field},{"severity","Error"}}};
}
Result done() { return {true,Json::object()}; }
Result mode() { return error("LS403","This operation requires Edit mode on the engine thread"); }
ComponentScript* locate(GameObject* o,const std::string& id,size_t& index)
{
    if (auto c=o->GetComponent<ComponentScript>(SCRIPT))
        for (size_t i=0;i<c->entries.size();i++) if (c->entries[i].instanceId==id) { index=i; return c; }
    for (auto child:o->children) if (auto c=locate(child,id,index)) return c;
    return nullptr;
}
bool contains(const Json& values,const Json& value)
{
    return std::find(values.begin(),values.end(),value)!=values.end();
}

CO_TYPE nativeType(const std::string& name)
{
    if (name=="Lightsteam.Transform") return TRANSFORM;
    if (name=="Lightsteam.MeshRenderer") return MESH_RENDERER;
    if (name=="Lightsteam.Material") return MATERIAL;
    if (name=="Lightsteam.Camera") return CAMERA;
    for (auto shape:PhysicsQueries::shapes)
        if (name==std::string("Lightsteam.")+shape) return COLLIDERS;
    return NONE;
}

bool dependency(const Json& object,const Json& classes,const std::string& name,const std::string& ignore={})
{
    auto type=nativeType(name);
    for (auto& c:object.at("Components")) {
        if (type!=NONE && c.at("Type")==type && type!=COLLIDERS) return true;
        if (c.at("Type")==COLLIDERS) for (auto& entry:c.at("Entries"))
            if (name=="Lightsteam.Collider" || name=="Lightsteam."+entry.value("shape","")) return true;
        if (c.at("Type")==SCRIPT) for (auto& entry:c.at("Entries")) {
            auto t=entry.value("className","");
            if (entry.at("instanceId")!=ignore && classes.contains(t) && contains(classes.at(t).at("bases"),name)) return true;
        }
    }
    return false;
}

using ResourceCheck=std::function<void(std::string,RESOURCE_TYPE)>;
void checkValue(const Json& field,const Json& value,const Json& objects,const Json& classes,const ResourceCheck& resource)
{
    auto kind=field.at("kind").get<std::string>();
    auto type=field.at("type").get<std::string>();
    if (value.is_null() && (kind=="object" || kind=="script" || kind=="component" || kind=="resource" || kind=="string" || kind=="collection")) return;
    if (kind=="number" && value.is_number()) {
        auto n=value.get<long double>();
        if (field.value("integral",false) && !value.is_number_integer()) throw std::runtime_error("Use an integer");
        if (std::isfinite(n) && (!field.contains("min") || n>=field.at("min").get<long double>()) &&
            (!field.contains("max") || n<=field.at("max").get<long double>()) &&
            (type!="System.Single" || std::abs(n)<=FLT_MAX)) return;
        throw std::runtime_error("Value outside the allowed range");
    }
    if (kind=="bool" && value.is_boolean()) return;
    if (kind=="string" && value.is_string()) return;
    if (kind=="enum" && contains(field.at("choices"),value)) return;
    if (kind=="vector" && value.is_object() && field.at("axes").size()==value.size()) {
        for (auto& axis:field.at("axes")) if (!value.at(axis.get<std::string>()).is_number()) throw std::runtime_error("Expected numeric coordinates");
        return;
    }
    if (kind=="collection" && value.is_array()) {
        for (auto& item:value) checkValue(field.at("element"),item,objects,classes,resource);
        return;
    }
    if (kind=="resource" && value.is_string() && value!="") {
        auto expected = type=="Lightsteam.Texture" ? RESOURCE_TYPE::TEXTURE :
            type=="Lightsteam.MaterialAsset" ? RESOURCE_TYPE::MATERIAL :
            type=="Lightsteam.Prefab" ? RESOURCE_TYPE::PREFAB :
            type=="Lightsteam.Mesh" ? RESOURCE_TYPE::MESH : RESOURCE_TYPE::UNKNOWN;
        if (resource) resource(value,expected);
        else {
            auto& pool=ResourceProperties::Instance()->resources;
            if (!pool.contains(value) || !pool.at(value) || IsEditorDocument(pool.at(value)->GetType()) ||
                (expected!=RESOURCE_TYPE::UNKNOWN && pool.at(value)->GetType()!=expected))
                throw std::runtime_error("Select an existing "+type+" asset");
        }
        return;
    }
    if (value.is_string()) for (auto& o:objects) {
        if (o.at("UUID")==value && kind=="object") return;
        for (auto& c:o.at("Components")) {
            int k=c.at("Type");
            if (o.at("UUID")==value && kind=="component" &&
                ((k==TRANSFORM && type=="Lightsteam.Transform") || (k==CAMERA && type=="Lightsteam.Camera") ||
                (k==MATERIAL && type=="Lightsteam.Material") || (k==MESH_RENDERER && type=="Lightsteam.MeshRenderer"))) return;
            if (k==COLLIDERS && kind=="component") for (auto& e:c.at("Entries"))
                if (e.at("instanceId")==value && (type=="Lightsteam.Collider" || type=="Lightsteam."+e.value("shape",""))) return;
            if (k==SCRIPT && kind=="script") for (auto& e:c.at("Entries")) {
                auto name=e.at("className").get<std::string>();
                if (e.at("instanceId")==value && classes.contains(name) && contains(classes.at(name).at("bases"),type)) return;
            }
        }
    }
    throw std::runtime_error("Expected "+type+" or a compatible selection");
}
}

Json Project::assets() const
{
    Json result=Json::array();
    for (auto& [id,res]:ResourceProperties::Instance()->resources) if (res)
        result.push_back({{"id",id},{"path",res->GetAssetsFile()},{"name",res->GetName()},{"type",res->GetType()}});
    for (auto& [path,d]:files) result.push_back({{"id",d.id},{"path",path},{"name",path},{"type",RESOURCE_TYPE::SCRIPT}});
    return result;
}
Json Project::inspect(ModuleScene& scene,bool authored) const
{
    bool runtime=scene.Playing() && !authored;
    return {{"runtime",runtime},{"live",runtime && Scripts::running()?Scripts::invoke({{"op","inspect"}}):Json::object()},
        {"path",scene.Path(authored)},{"playing",scene.Playing()},{"paused",GameTime::IsPaused()},
        {"objects",Scripts::snapshot(runtime?SceneProperties::Instance()->root:scene.Authored())}};
}
void Project::drawGizmos(Application& app,const std::string& selected)
{
    try {
        Scripts::drawGizmos(app,dll,selected,[&](const std::string& id,const Json& values) {
            if (values.empty()) return;
            size_t index;
            auto component=locate(app.scene->Authored(),id,index);
            if (!component) throw std::runtime_error("Missing gizmo owner");
            auto& fields=component->entries[index].fields;
            auto before=fields;
            for (auto& [key,value] : values.items()) {
                auto result=setField(*app.scene,id,key,value);
                if (!result.ok) {
                    fields=std::move(before);
                    throw std::runtime_error(result.message());
                }
            }
        });
    } catch (const std::exception& e) {
        LOG(LOG_TYPE::ERRO,"Gizmos: %s",e.what());
    }
}

Result Project::attach(ModuleScene& scene,std::string object,std::string type)
{
    if (!main() || scene.Playing()) return mode();
    auto o=Scripts::find(scene.Authored(),object);
    if (!o || !classes.contains(type)) return error("LS404","Choose an existing object and compiled behaviour");
    auto objectData=o->Save();
    std::set<std::string> active;
    std::vector<std::string> plan;
    auto schedule=[&](auto& self,const std::string& name)->void {
        if (!active.insert(name).second) throw std::runtime_error("Circular dependency: "+name);
        if (!nativeType(name)) {
            if (!classes.contains(name)) throw std::runtime_error("Unknown dependency: "+name);
            auto& info=classes.at(name);
            if (info.contains("uniqueBase") && info.at("uniqueBase").is_string()) {
                auto limit=info.at("uniqueBase").get<std::string>();
                if (dependency(objectData,classes,limit) || std::ranges::any_of(plan,[&](auto& other) {
                    return classes.contains(other) && contains(classes.at(other).at("bases"),limit);
                })) throw std::runtime_error("Duplicate component: "+limit);
            }
            if (info.contains("requires")) for (auto& req:info.at("requires")) {
                auto required=req.get<std::string>();
                if (!dependency(objectData,classes,required) && std::find(plan.begin(),plan.end(),required)==plan.end()) self(self,required);
            }
        }
        active.erase(name);
        plan.push_back(name);
    };
    try { schedule(schedule,type); }
    catch (const std::exception& e) { return error("LS422",e.what()); }
    auto c=o->GetComponent<ComponentScript>(SCRIPT);
    if (!c) c=static_cast<ComponentScript*>(o->CreateComponent(SCRIPT));
    for (auto& name:plan) {
        auto kind=nativeType(name);
        if (kind==COLLIDERS) PhysicsQueries::add(o,name.substr(11));
        else if (kind!=NONE) {
            if ((kind==CAMERA || kind==MESH_RENDERER) && !o->GetComponent(TRANSFORM)) o->CreateComponent(TRANSFORM);
            if (!o->GetComponent(kind)) o->CreateComponent(kind);
        } else c->entries.push_back({LS_UUID::Generate(),classes.at(name).at("assetId"),name});
    }
    return {true,Json(c->entries.back())};
}
Result Project::change(ModuleScene& scene,std::string id,Change change,std::string type)
{
    if (!main() || scene.Playing()) return mode();
    size_t i;
    auto c=locate(scene.Authored(),id,i);
    if (!c) return error("LS404","Unknown script instance",id);
    auto& entries=c->entries;
    auto& e=entries[i];
    switch(change) {
    case Change::Remove: entries.erase(entries.begin()+i); break;
    case Change::Up: if (i) std::swap(e,entries[i-1]); break;
    case Change::Down: if (i+1<entries.size()) std::swap(e,entries[i+1]); break;
    case Change::Reassign:
        if (!classes.contains(type)) return error("LS404","Select a compiled behaviour",id);
        e.assetId=classes.at(type).at("assetId");
        e.className=type;
        break;
    default: e.enabled=change==Change::Enable;
    }
    return done();
}
Result Project::setField(ModuleScene& scene,std::string id,std::string key,Json value)
{
    if (!main() || scene.Playing()) return mode();
    size_t i;
    auto c=locate(scene.Authored(),id,i);
    if (!c) return error("LS404","Unknown script instance",id,key);
    auto& e=c->entries[i];
    if (!classes.contains(e.className) || classes.at(e.className).at("assetId")!=e.assetId ||
        !classes.at(e.className).at("fields").contains(key)) return error("LS404","Missing behaviour or field",id,key);
    auto& field=classes.at(e.className).at("fields").at(key);
    try { checkValue(field,value,Scripts::snapshot(scene.Authored()),classes,{}); }
    catch (const std::exception& ex) {
        auto result=error("LS422",ex.what(),id,key);
        result.data["expected"]=field;
        return result;
    }
    auto leaf=&field;
    while (leaf->contains("element")) leaf=&leaf->at("element");
    auto kind=leaf->at("kind");
    e.fields[key]={{"type",field.at("type")},{"value",value},{"reference",kind=="object" || kind=="component" || kind=="script"}};
    return done();
}
Result Project::validate(const Json& objects,ResourceCheck resource) const
{
    for (auto& o:objects) for (auto& c:o.at("Components")) if (c.at("Type")==SCRIPT)
        for (auto& entry:c.at("Entries")) {
            auto name=entry.at("className").get<std::string>(), id=entry.at("instanceId").get<std::string>();
            if (!classes.contains(name) || classes.at(name).at("assetId")!=entry.at("assetId"))
                return error("LS404","Missing script "+name+" on "+o.at("Name").get<std::string>(),id);
            auto& info=classes.at(name);
            if (info.contains("uniqueBase") && info.at("uniqueBase").is_string() &&
                dependency(o,classes,info.at("uniqueBase"),id))
                return error("LS422","Duplicate component "+name,id);
            if (info.contains("requires")) for (auto& req:info.at("requires"))
                if (!dependency(o,classes,req,id)) return error("LS422",name+" requires "+req.get<std::string>(),id);
            auto& schema=info.at("fields");
            for (auto& [key,field]:entry.at("fields").items()) {
                if (!schema.contains(key) || schema.at(key).at("type")!=field.at("type"))
                    return error("LS410","Missing or incompatible saved field "+name+"."+key,id,key);
                try { checkValue(schema.at(key),field.at("value"),objects,classes,resource); }
                catch (const std::exception& ex) { return error("LS422",name+"."+key+": "+ex.what(),id,key); }
            }
        }
    return done();
}
Result Project::resetField(ModuleScene& scene,std::string id,std::string key)
{
    if (!main() || scene.Playing()) return mode();
    size_t i;
    auto c=locate(scene.Authored(),id,i);
    if (!c || !c->entries[i].fields.contains(key)) return error("LS404","Unknown field override",id,key);
    c->entries[i].fields.erase(key);
    return done();
}
Result Project::build(const GameBuilder::Settings& settings) try
{
    if (!main()) return mode();
    auto exe=GameBuilder::build(settings);
    return {true,{{"executable",exe.string()}}};
} catch (const std::exception& e) { return error("LS501",e.what()); }

Result Project::sceneFile(ModuleScene& scene,const std::string& path,bool save) try
{
    if (!main() || scene.Playing()) return mode();
    namespace fs=std::filesystem;
    auto relative=fs::weakly_canonical(fs::absolute(path)).lexically_relative(fs::weakly_canonical(fs::absolute("Project/Scenes")));
    if (fs::path(path).is_absolute() || relative.empty() || *relative.begin()==".." || !path.ends_with(".sc"))
        return error("LS400","Choose a .sc file under Project/Scenes");
    if (save?scene.SaveScene(path):scene.LoadScene(path)) return done();
    auto result=error("LS500",scene.LastError());
    result.data["path"]=path;
    return result;
} catch (const std::exception& e) { return error("LS500",e.what()); }

Result Project::duplicate(ModuleScene& scene,std::string id) try
{
    if (!main() || scene.Playing()) return mode();
    auto o=Scripts::find(scene.Authored(),id);
    if (!o || !o->parent) return error("LS404","Choose a non-root object");
    auto data=Scripts::snapshot(o);
    data[0].erase("Parent_UUID");
    for (auto& node:data) for (auto& c:node["Components"]) if (c.at("Type")==CAMERA) c["Main_camera"]=false;
    auto copy=SceneFormat::instantiate(data,true);
    auto fresh=copy->uuid;
    o->parent->AddChildren(copy.release());
    return {true,{{"id",fresh}}};
} catch (const std::exception& e) { return error("LS500",e.what()); }
Result Project::control(ModuleScene& scene,Control command) try
{
    if (!main() || scene.Playing()==(command==Control::Play)) return error("LS403","Invalid Play state or thread");
    switch(command) {
    case Control::Play: {
        auto checked=verify();
        if (!checked.ok) return checked;
        auto settings=GameBuilder::loadSettings();
        auto& paths=settings.game.scenes;
        std::erase_if(paths,[&](auto& p){return std::find(settings.disabledScenes.begin(),settings.disabledScenes.end(),p)!=settings.disabledScenes.end();});
        if (auto valid=validate(Scripts::snapshot(scene.Authored())); !valid.ok) return valid;
        PlayerAPI::configure(settings.game);
        scene.Play(paths,dll);
        break;
    }
    case Control::Stop: scene.Stop(); break;
    case Control::Pause: GameTime::Pause(); break;
    case Control::Resume: GameTime::Unpause(); break;
    case Control::Tick:
        if (!GameTime::IsPaused()) return error("LS403","Pause before Tick");
        scene.Step(1.f/60,true);
        break;
    }
    return done();
} catch (const std::exception& e) { return error("LS500",e.what()); }
}
