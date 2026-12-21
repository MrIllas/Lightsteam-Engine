#include "Application.h"
#include "ScriptRuntime.h"
#include "ModuleScene.h"
#include "ModuleInput.h"
#include "ModuleResources.h"
#include "ModuleCamera3D.h"
#include "ComponentMaterial.h"
#include "ComponentScript.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "GameTime.h"
#include "MeshImporter.h"
#include "Material.h"
#include "ShaderUniform.h"
#include "Graphics.h"
#include "imgui.h"
#include <set>
#include <thread>

namespace Scripts {
bool gameFocused = false;
Json messages = Json::array();
namespace {
Application* app = nullptr;
std::thread::id thread;
std::vector<std::unique_ptr<GameObject>> created;
std::vector<std::pair<std::string,std::string>> parents;
std::vector<std::string> destroyed;
bool ending = false;

GameObject* root() { return SceneProperties::Instance()->root; }

template<class Fn> void visit(GameObject* o, const Fn& fn)
{
    fn(o);
    for (auto child : o->children) visit(child,fn);
}

GameObject* resolve(const std::string& id)
{
    for (auto& pending : created) if (pending->uuid == id) return pending.get();
    return find(root(),id);
}

void discard() { created.clear(); destroyed.clear(); parents.clear(); }

void commit()
{
    for (auto& item : created) root()->AddChildren(item.release());
    created.clear();
    for (auto& [id,p] : parents) {
        auto object = resolve(id);
        auto parent = p.empty() ? root() : resolve(p);
        if (object && parent && object!=root()) object->SetParent(parent);
    }
    parents.clear();
    auto queue = std::exchange(destroyed,{});
    for (auto& id : queue) {
        auto object = resolve(id);
        if (!object || object==root()) continue;
        Json ids = Json::array();
        visit(object,[&](auto o){ ids.push_back(o->uuid); });
        invoke({{"op","remove"},{"ids",ids}});
        object->parent->RemoveChildren(object);
        delete object;
    }
}

Json vector(float3 p) { return {{"X",p.x},{"Y",p.y},{"Z",p.z}}; }
float3 vector(const Json& p) { return {p.at("X"),p.at("Y"),p.at("Z")}; }

Json transform(ComponentTransform& t, const std::string& op, const Json& value)
{
    bool set = !value.is_null();
    if (op=="scale" || op=="position" || op=="euler") {
        auto& v = op=="scale" ? t.localScale : op=="position" ? t.position : t.rotation;
        if (set) v = vector(value);
        return vector(v);
    }
    auto parent = t.owner->parent ? t.owner->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
    if (op=="world") {
        auto m = parent ? parent->GetWorldMatrix().Transposed() : float4x4::identity;
        if (set) {
            if (fabsf(m.Determinant3())<1e-8f) throw std::runtime_error("Singular parent transform");
            t.position = m.Inverted().TransformPos(vector(value));
        }
        return vector(m.TransformPos(t.position));
    }
    if (op!="orientation" && op!="rotation") throw std::runtime_error("Invalid transform operation");
    Quat basis=Quat::identity;
    if (op=="orientation") for (auto p=parent; p; p=p->owner->parent ? p->owner->parent->GetComponent<ComponentTransform>(TRANSFORM) : nullptr)
        basis=p->GetRotationAsQuat()*basis;
    if (set) {
        Quat q(value.at("X"),value.at("Y"),value.at("Z"),value.at("W"));
        if (q.LengthSq()<1e-10f) throw std::runtime_error("Zero quaternion");
        t.rotation=(basis.Inverted()*q.Normalized()).ToEulerXYZ()*RADTODEG;
    }
    auto q=basis*t.GetRotationAsQuat();
    return {{"X",q.x},{"Y",q.y},{"Z",q.z},{"W",q.w}};
}

Json uniform(Material& mat,const std::string& name,const Json& value)
{
    mat.GetShader();
    for (auto u : mat.uniforms) if (u->name==name) {
        nlohmann::JsonData saved;
        saved.data=u->GetJSON();
        if (value.is_null()) return saved.data.at("Value");
        auto& before=saved.data.at("Value");
        if ((u->type==Graphics::Int && !value.is_number_integer()) ||
            (u->type==Graphics::UInt && !value.is_number_unsigned()) ||
            u->type==Graphics::Mat4 || (before.is_array() && (!value.is_array() || before.size()!=value.size())) ||
            before.is_number()!=value.is_number() || before.is_boolean()!=value.is_boolean() ||
            before.is_string()!=value.is_string()) throw std::runtime_error("Wrong shader parameter type: "+name);
        if (u->isTexture() && value!="") {
            auto& pool=ResourceProperties::Instance()->resources;
            if (!pool.contains(value) || pool.at(value)->GetType()!=RESOURCE_TYPE::TEXTURE)
                throw std::runtime_error("Missing texture");
        }
        saved.data["Value"]=value;
        u->SetJSON(saved);
        return true;
    }
    throw std::runtime_error("Unknown shader parameter: "+name);
}

Json process(const Json& r)
{
    if (!app || thread!=std::this_thread::get_id()) throw std::runtime_error("Engine thread required");
    auto op=r.at("op").get<std::string>(), id=r.at("id").get<std::string>(), key=r.at("key").get<std::string>();
    auto& value=r.at("value");
    bool set=!value.is_null();
    if (op=="log" || op=="fault") {
        auto text=op=="log" ? value.get<std::string>() : id+" / "+key+" / "+value.at("phase").get<std::string>()+" "+value.at("message").get<std::string>();
        auto level=op=="fault" || key=="error" ? LOG_TYPE::ERRO : key=="warning" ? LOG_TYPE::ATTENTION : LOG_TYPE::ENGINE;
        LOG(level,"%s",text.c_str());
        if (messages.size()>=256) messages.erase(messages.begin());
        auto message=r;
        message["code"]=op=="fault"?"LS600":"LSLOG";
        message["severity"]=level==LOG_TYPE::ERRO?"Error":level==LOG_TYPE::ATTENTION?"Warning":"Info";
        if (op=="fault") {
            message["objectId"]=id;
            message["instanceId"]=key;
        }
        messages.push_back(std::move(message));
        return true;
    }
    if (op=="scene") return std::filesystem::path(app->scene->CurrentPath()).stem().string();
    if (op=="load") {
        if (ending || !(set ? app->scene->RequestBuildScene(value.get<size_t>()) : app->scene->RequestBuildScene(key)))
            throw std::runtime_error("Scene not enabled in Build Settings");
        return true;
    }
    if (op=="resource") {
        auto& resources=ResourceProperties::Instance()->resources;
        return resources.contains(id) && resources.at(id) ? int(resources.at(id)->GetType()) : -1;
    }
    if (op=="time") {
        if (set) GameTime::SetTimeScale(std::clamp(value.get<float>(),0.f,10.f));
        return GameTime::GetTimeScale();
    }
    bool input = app->game || (gameFocused && !ImGui::GetIO().WantTextInput);
    auto in=app->input;
    if (op=="key" || op=="mouse") {
        auto code=value.get<int>();
        if (code<1 || code>=(op=="key" ? SDL_SCANCODE_COUNT : 6)) throw std::runtime_error("Invalid input code");
        return !input ? KEY_IDLE : op=="key" ? in->GetKey(code) : in->GetMouseButton(code);
    }
    if (op=="wheel") return input ? in->GetMouseZ() : 0.f;
    if (op=="pointer" || op=="motion")
        return {{"X",!input?0.f:op=="pointer"?in->GetMouseX():in->GetMouseXMotion()},
                {"Y",!input?0.f:op=="pointer"?in->GetMouseY():in->GetMouseYMotion()}};
    if (op=="create") {
        created.push_back(std::make_unique<GameObject>(key));
        return created.back()->uuid;
    }
    if (op=="find") {
        std::string found;
        visit(root(),[&](auto o){ if (o->name==key && found.empty()) found=o->uuid; });
        return found;
    }
    auto cams=CameraProperties::Instance();
    if (op=="camera" && id.empty()) return size_t(cams->mainCameraId)<cams->gameCameras.size() ?
        cams->gameCameras[cams->mainCameraId]->owner->uuid : "";
    auto o=resolve(id);
    if (op=="exists") return o!=nullptr;
    if (!o) throw std::runtime_error("Stale object "+id);
    if (op=="eligible") {
        for (auto p=o; p; p=p->parent) if (!p->active) return false;
        auto c=o->GetComponent(SCRIPT);
        return c && c->active;
    }
    if (op=="destroy") {
        if (o==root()) throw std::runtime_error("Cannot destroy the scene root");
        destroyed.push_back(id);
        return true;
    }
    if (op=="name") { if (set) o->name=value.get<std::string>(); return o->name; }
    if (op=="active") { if (set) o->active=value; return o->active; }
    if (op=="parent") {
        if (set) {
            auto p=value=="" ? root() : resolve(value);
            if (!p || o==root()) throw std::runtime_error("Invalid parent");
            for (auto a=p; a; a=a->parent) if (a==o) throw std::runtime_error("Cyclic parent");
            parents.emplace_back(id,p->uuid);
        }
        return o->parent ? o->parent->uuid : "";
    }
    if (op=="children") {
        Json ids=Json::array();
        for (auto c : o->children) ids.push_back(c->uuid);
        return ids;
    }
    if (op=="has" || op=="enabled") {
        auto c=o->GetComponent(key=="Transform"?TRANSFORM:key=="MeshRenderer"?MESH_RENDERER:key=="Camera"?CAMERA:key=="Material"?MATERIAL:NONE);
        if (op=="has") return c!=nullptr;
        if (!c) throw std::runtime_error("Missing component "+key);
        if (set) c->active=value;
        return c->active;
    }
    if (op=="camera" || op=="fov") {
        auto c=o->GetComponent<ComponentCamera>(CAMERA);
        if (!c) throw std::runtime_error("Camera required");
        if (op=="camera") {
            for (size_t i=0;i<cams->gameCameras.size();++i)
                if ((cams->gameCameras[i]->isMainCamera=(cams->gameCameras[i]==c))) cams->mainCameraId=int(i);
            return id;
        }
        auto& f=c->camera.frustum;
        if (set) {
            float aspect=tanf(f.horizontalFov/2)/tanf(f.verticalFov/2);
            f.verticalFov=std::clamp(value.get<float>(),1.f,179.f)*DEGTORAD;
            c->camera.SetAspectRatio(aspect);
        }
        return f.verticalFov*RADTODEG;
    }
    if (op=="uniform" || op=="material") {
        auto c=o->GetComponent<ComponentMaterial>(MATERIAL);
        if (!c || !c->material) throw std::runtime_error("Material required");
        if (op=="material") return c->material->uuid;
        return uniform(*c->material,key,value);
    }
    if (auto t=o->GetComponent<ComponentTransform>(TRANSFORM)) return transform(*t,op,value);
    throw std::runtime_error("Transform required");
}
}

const char* __cdecl dispatch(const char* request) noexcept
{
    thread_local std::string result;
    try { result=process(Json::parse(request)).dump(); }
    catch (const std::exception& e) { result=Json{{"error",e.what()}}.dump(-1,' ',false,Json::error_handler_t::replace); }
    return result.c_str();
}

GameObject* find(GameObject* o,const std::string& id)
{
    if (o->uuid==id) return o;
    for (auto c : o->children) if (auto match=find(c,id)) return match;
    return nullptr;
}
Json snapshot(GameObject* o)
{
    std::vector<Json> objects;
    MeshImporter::SaveGameObjects(o,objects);
    return objects;
}
bool running() { return app!=nullptr; }
void start(Application& instance,const std::filesystem::path& assembly)
{
    messages=Json::array();
    if (assembly.empty()) return;
    app=&instance;
    thread=std::this_thread::get_id();
    invoke({{"op","start"},{"path",std::filesystem::absolute(assembly).generic_string()}});
}
void bind()
{
    Json entries=Json::array();
    visit(root(),[&](GameObject* o){
        if (auto c=o->GetComponent<ComponentMaterial>(MATERIAL)) c->Isolate();
        if (auto c=o->GetComponent<ComponentScript>(SCRIPT)) for (auto& entry : c->entries) {
            Json data=entry;
            data["object"]=o->uuid;
            entries.push_back(data);
        }
    });
    if (app) invoke({{"op","bind"},{"entries",entries}});
    else if (!entries.empty()) throw std::runtime_error("Missing GameScripts.dll");
}
void leave()
{
    ending=true;
    if (app) invoke({{"op","leave"}});
    discard();
    ending=false;
}
void stop()
{
    ending=true;
    if (app) try {
        invoke({{"op","stop"}});
        if (invoke({{"op","check"}}).at("alive")) {
            LOG(LOG_TYPE::ATTENTION,"GameScripts context still referenced. Check static subscriptions and threads.");
            messages.push_back({{"op","leak"}});
        }
    } catch (const std::exception& e) { LOG(LOG_TYPE::ERRO,"%s",e.what()); }
    discard();
    app=nullptr;
    ending=false;
}
void step(float delta,bool tick)
{
    if (!app) return;
    invoke({{"op","step"},{"delta",delta},{"tick",tick},{"elapsed",GameTime::GetGameTimeSinceStart()}});
    commit();
}
}
