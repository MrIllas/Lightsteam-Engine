#include "Application.h"
#include "ScriptRuntime.h"
#include "RuntimeObjects.h"
#include "PhysicsQueries.h"
#include "PlayerAPI.h"
#include "Gizmos/Gizmos.h"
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
const Json* syntheticInput = nullptr;
bool gameFocused = false;
Json messages = Json::array();
namespace {
Application* app = nullptr;
std::thread::id thread;
std::vector<std::unique_ptr<GameObject>> created;
std::vector<std::pair<std::string,std::string>> parents;
std::vector<std::string> destroyed;
bool ending = false;
bool gameGizmos = false, nextGameGizmos = false, consumedLeft = false;
Json pausedDrawings = Json::array();
std::string previewAssembly;
Json previewEntries;
const GizmoFields* editFields = nullptr;

GameObject* root() { return SceneProperties::Instance()->root; }

template<class Fn> void visit(GameObject* o, const Fn& fn)
{
    fn(o);
    for (auto child : o->children) visit(child,fn);
}

GameObject* resolve(const std::string& id)
{
    for (auto& pending : created) if (auto node=find(pending.get(),id)) return node;
    return find(root(),id);
}

void discard()
{
    PlayerAPI::sceneChanged();
    created.clear();
    destroyed.clear();
    parents.clear();
    if (gameGizmos) Gizmos::ClearGame();
    gameGizmos = nextGameGizmos = consumedLeft = false;
    pausedDrawings.clear();
}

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
    if (op=="localToWorld") {
        auto m = t.GetWorldMatrix().Transposed();
        Json data = Json::array();
        for (auto& row : m.v) for (float v : row) data.push_back(v);
        return data;
    }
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
        auto level=LOG_TYPE::ENGINE;
        if (op=="fault" || key=="error") level=LOG_TYPE::ERRO;
        else if (key=="warning") level=LOG_TYPE::ATTENTION;
        else if (key=="success") level=LOG_TYPE::SUCCESS;
        else if (key=="print") level=LOG_TYPE::NONE;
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
    if (op=="gizmoDraw" || op=="gizmoHandle") {
        auto& view = Gizmos::Detail::view;
        if (!view.camera) throw std::runtime_error("No active gizmo viewport");
        auto submit = [&](const Json& command) {
            auto result = Gizmos::Detail::Command(command);
            if (view.game) {
                consumedLeft |= view.submitted;
                if (!app->game) pausedDrawings.push_back(command);
            }
            return result;
        };
        if (op=="gizmoHandle") return submit(value);
        for (auto& command : value) submit(command);
        return true;
    }
    if (editFields) {
        if (op=="gizmoEdit") {
            if (!Gizmos::Detail::view.submitted) return false;
            auto owner=resolve(id);
            auto t=owner ? owner->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
            auto& changes=value.at("transform");
            if (!changes.empty() && !t) throw std::runtime_error("Transform required");
            if (changes.empty()) (*editFields)(key,value.at("fields"));
            else {
                auto p=t->position, r=t->rotation, s=t->localScale;
                try {
                    for (auto& [name,data] : changes.items()) transform(*t,name,data);
                    (*editFields)(key,value.at("fields"));
                } catch (...) {
                    t->position=p; t->rotation=r; t->localScale=s;
                    throw;
                }
            }
            return true;
        }
        if ((set && op!="key" && op!="mouse" && op!="projection" && op!="cast") || (op=="player" && key=="quit") || op=="create" || op=="destroy" ||
            op=="load" || (op=="camera" && !id.empty()))
            throw std::runtime_error("Scene changes are restricted during Edit gizmo callbacks");
    }
    Json result;
    if (op=="layers" || op=="cast" || op=="findCollider") {
        PhysicsQueries::process(r,result,root(),nullptr);
        if (op=="findCollider" && result.is_null()) for (auto& pending:created) {
            PhysicsQueries::process(r,result,pending.get(),nullptr);
            if (!result.is_null()) break;
        }
        return result;
    }
    if (op=="root") return root()->uuid;
    if (op=="sceneCount") return app->scene->included.size();
    if (op=="buildIndex") {
        auto& paths=app->scene->included;
        for (size_t i=0;i<paths.size();++i)
            if (std::filesystem::path(paths[i]).lexically_normal()==std::filesystem::path(app->scene->CurrentPath()).lexically_normal()) return i;
        return -1;
    }
    if (op=="objects" || op=="namedObjects") {
        auto ids=Json::array();
        auto collect=[&](auto& self,GameObject* node)->void {
            if (id!="all" && !node->active) return;
            if (node!=root() && (op=="objects" || key==node->name)) ids.push_back(node->uuid);
            for (auto child:node->children) self(self,child);
        };
        collect(collect,root());
        return ids;
    }
    if (op=="resources" || op=="resourceName") return RuntimeObjects::resources(op,id);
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
    if (op=="mouse" && value==SDL_BUTTON_LEFT && consumedLeft) return KEY_IDLE;
    if (syntheticInput) {
        const auto& data = *syntheticInput;
        if (op=="key" || op=="mouse") {
            auto group = data.find(op);
            return group==data.end() ? 0 : group->value(std::to_string(value.get<int>()),0);
        }
        if (op=="wheel") return data.value(op,0.f);
        if (op=="pointer" || op=="motion") {
            auto point=data.value(op,std::vector<float>{0,0});
            return {{"X",point.at(0)},{"Y",point.at(1)}};
        }
    }
    bool input = app->game || (gameFocused && ImGui::GetCurrentContext() && !ImGui::GetIO().WantTextInput);
    if (op=="player" || op=="projection" || op=="pointer" || op=="motion") {
        if (!PlayerAPI::process(r,result,*app,op=="projection"?resolve(id):nullptr,input))
            throw std::runtime_error("Unknown player query");
        return result;
    }
    auto in=app->input;
    if (op=="key" || op=="mouse") {
        auto code=value.get<int>();
        if (code<1 || code>=(op=="key" ? SDL_SCANCODE_COUNT : 6)) throw std::runtime_error("Invalid input code");
        return !input ? KEY_IDLE : op=="key" ? in->GetKey(code) : in->GetMouseButton(code);
    }
    if (op=="wheel") return input ? in->GetMouseZ() : 0.f;
    if (op=="primitive") {
        created.push_back(RuntimeObjects::primitive(key));
        return created.back()->uuid;
    }
    if (op=="instantiate") {
        auto source=id.empty() ? nullptr : resolve(id);
        if (!id.empty() && (!source || source==root())) throw std::runtime_error("Cannot clone this object.");
        auto entries=Json::array();
        created.push_back(RuntimeObjects::spawn(source,key,value,entries));
        return {{"id",created.back()->uuid},{"entries",std::move(entries)}};
    }
    if (op=="cancelSpawn") {
        std::erase_if(created,[&](auto& node){ return node->uuid==id; });
        std::erase_if(parents,[&](auto& pair){ return pair.first==id; });
        return true;
    }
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
    if (op=="subtree") {
        auto ids=Json::array();
        visit(o,[&](auto node){ids.push_back(node->uuid);});
        return ids;
    }
    if (op=="componentId" || op=="enabled" || op=="addComponent" || op=="removeComponent" || op=="mesh" ||
        op=="material" || op=="uniforms" || op=="attach" || op=="detach")
        return RuntimeObjects::component(*o,op,key,value);
    if (op=="layer" || op=="collider" || op=="colliders" || op=="meshBounds") {
        PhysicsQueries::process(r,result,root(),o);
        return result;
    }
    if (op=="eligible" || op=="activeHierarchy") {
        for (auto p=o; p; p=p->parent) if (!p->active) return false;
        if (op=="activeHierarchy") return true;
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
    if (op=="uniform") {
        auto c=o->GetComponent<ComponentMaterial>(MATERIAL);
        if (!c || !c->material) throw std::runtime_error("Material required");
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
bool running() { return app!=nullptr && !editFields; }

void closePreview()
{
    if (previewAssembly.empty()) return;
    previewAssembly.clear();
    previewEntries.clear();
    invoke({{"op","closePreview"}});
}

void drawGizmos(Application& instance, const std::string& assembly, const std::string& selected, const GizmoFields& save)
{
    Json request={{"op","gizmos"},{"selected",selected}};
    if (instance.scene->Playing()) {
        if (running()) invoke(request);
        return;
    }
    if (assembly.empty()) { closePreview(); return; }
    Json entries=Json::array();
    visit(root(),[&](GameObject* o){
        if (auto c=o->GetComponent<ComponentScript>(SCRIPT)) for (auto& e : c->entries) {
            Json data=e;
            data["object"]=o->uuid;
            entries.push_back(std::move(data));
        }
    });
    if (entries.empty()) { closePreview(); return; }
    request["path"]=std::filesystem::absolute(assembly).generic_string();
    if (previewAssembly!=assembly || previewEntries!=entries) {
        previewAssembly=assembly;
        previewEntries=std::move(entries);
        request["entries"]=previewEntries;
    }
    thread=std::this_thread::get_id();
    app=&instance;
    editFields=&save;
    try { invoke(request); }
    catch (...) {
        editFields=nullptr;
        app=nullptr;
        closePreview();
        throw;
    }
    editFields=nullptr;
    app=nullptr;
}
void start(Application& instance,const std::filesystem::path& assembly)
{
    closePreview();
    messages=Json::array();
    if (assembly.empty()) return;
    app=&instance;
    thread=std::this_thread::get_id();
    invoke({{"op","start"},{"editor",instance.game==nullptr},{"path",std::filesystem::absolute(assembly).generic_string()}});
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
    if (app) nextGameGizmos=gameGizmos=invoke({{"op","bind"},{"entries",entries}}).at("gameGizmos");
    else if (!entries.empty()) throw std::runtime_error("Missing GameScripts.dll");
}
bool hasGameGizmos() { return gameGizmos; }

void beginGameFrame()
{
    // A runtime attachment must not switch simulation phases halfway through a frame.
    if (gameGizmos && !nextGameGizmos) {
        Gizmos::ClearGame();
        pausedDrawings.clear();
    }
    gameGizmos=nextGameGizmos;
    if (!consumedLeft) return;
    auto state = app->input->GetMouseButton(SDL_BUTTON_LEFT);
    if (state == KEY_IDLE || state == KEY_DOWN) consumedLeft = false;
}

void drawGameGizmos(Camera& camera, float x, float y, float width, float height, bool hovered)
{
    if (!gameGizmos) return;
    bool paused = GameTime::IsPaused();
    Gizmos::Begin(camera,{x,y},{width,height},hovered,true,paused);
    if (paused) {
        for (auto& command : pausedDrawings) Gizmos::Detail::Command(command);
    } else {
        pausedDrawings.clear();
        invoke({{"op","gameGizmos"},{"delta",GameTime::GetDeltaTime()},{"elapsed",GameTime::GetGameTimeSinceStart()}});
    }
    Gizmos::End();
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
    PlayerAPI::reset();
    app=nullptr;
    ending=false;
}
void step(float delta,bool tick)
{
    if (!app) return;
    PlayerAPI::beginFrame();
    nextGameGizmos=invoke({{"op","step"},{"delta",delta},{"tick",tick},{"elapsed",GameTime::GetGameTimeSinceStart()}}).at("gameGizmos");
    commit();
}
}
