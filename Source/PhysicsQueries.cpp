#include "GameObject.h"
#include "PhysicsQueries.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "ResourceMesh.h"
#include "PlayerAPI.h"
#include "LSUUID.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
using Json = nlohmann::ordered_json;

Json vectorJson(float3 v) { return {{"X",v.x},{"Y",v.y},{"Z",v.z}}; }
float3 vectorValue(const Json& j) { return {j.at("X"), j.at("Y"), j.at("Z")}; }

void checkShape(const std::string& shape)
{
    auto& names = PhysicsQueries::shapes;
    if (std::find(std::begin(names),std::end(names),shape)==std::end(names))
        throw std::runtime_error("Invalid collider shape: "+shape);
}

const Meshe* meshOf(GameObject* o)
{
    auto renderer=o->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
    auto resource=renderer ? renderer->Resource() : nullptr;
    auto mesh=resource ? resource->meshRenderer : nullptr;
    return mesh && !mesh->planDelete ? &mesh->mesh : nullptr;
}

AABB bounds(const QueryCollider* c, const Meshe* mesh, const float4x4& world)
{
    AABB box;
    if (!c || c->shape=="MeshCollider") {
        if (mesh) box=mesh->localAABB;
        else box.SetFromCenterAndSize(float3::zero,float3::zero);
    } else {
        auto size=c->size;
        if (c->shape!="BoxCollider") {
            size=float3::one*(c->radius*2);
            if (c->shape=="CapsuleCollider") size[c->direction]=std::max(c->height,c->radius*2);
        }
        box.SetFromCenterAndSize(c->center,size);
    }
    AABB result;
    result.SetNegativeInfinity();
    for (int i=0;i<8;++i) result.Enclose(world.TransformPos(box.CornerPoint(i)));
    return result;
}

Json boundsJson(GameObject* o, const QueryCollider* c)
{
    auto transform=o->GetComponent<ComponentTransform>(TRANSFORM);
    if (!transform) throw std::runtime_error("Transform required");
    auto box=bounds(c,meshOf(o),transform->GetWorldMatrix().Transposed());
    return {{"Center",vectorJson(box.CenterPoint())},{"Size",vectorJson(box.Size())}};
}

struct Beam {
    float3 origin, direction;
    float3 at(float distance) const { return origin+direction*distance; }
};

struct Hit {
    float distance;
    float3 normal = {0,0,0};
    int triangle = -1;
    float2 uv = {0,0};
    GameObject* owner = nullptr;
    const QueryCollider* collider = nullptr;
    size_t order=0;
};

bool boxHit(const Beam& ray, float3 low, float3 high, Hit& hit, bool broadPhase=false)
{
    float enter=-FLT_MAX, exit=hit.distance;
    float3 normal=float3::zero;
    for (int i=0;i<3;++i) {
        float start=ray.origin[i], step=ray.direction[i];
        if (step==0) {
            if (start<low[i] || start>high[i]) return false;
            continue;
        }
        float a=(low[i]-start)/step, b=(high[i]-start)/step;
        if (a>b) std::swap(a,b);
        if (a>enter) {
            enter=a;
            normal=float3::zero;
            normal[i]=step>0 ? -1.f : 1.f;
        }
        exit=std::min(exit,b);
        if (exit<enter || exit<0) return false;
    }
    if (broadPhase) return true;
    if (enter<0) return false;
    hit.distance=enter;
    hit.normal=normal;
    return true;
}

bool firstRoot(float3 origin, float3 direction, float radius, float& distance)
{
    double a=direction.Dot(direction), b=origin.Dot(direction);
    double c=origin.Dot(origin)-double(radius)*radius;
    double discriminant=b*b-a*c;
    if (a==0 || b>0 || c<0 || discriminant<0) return false;
    distance=float((-b-std::sqrt(discriminant))/a);
    return true;
}

bool roundedHit(const Beam& ray, const QueryCollider& c, Hit& hit)
{
    int axis=c.direction;
    float extent=c.shape=="CapsuleCollider" ? std::max(0.f,c.height*.5f-c.radius) : 0;
    float3 origin=ray.origin-c.center;
    float3 nearest=origin;
    nearest[axis]-=std::clamp(origin[axis],-extent,extent);
    if (nearest.LengthSq()<c.radius*c.radius) return false;
    bool found=false;
    float t;
    if (extent>0) {
        float3 offset=origin, direction=ray.direction;
        offset[axis]=direction[axis]=0;
        if (firstRoot(offset,direction,c.radius,t) && t<=hit.distance &&
            std::abs(origin[axis]+ray.direction[axis]*t)<=extent) {
            hit.distance=t;
            hit.normal=offset+direction*t;
            found=true;
        }
    }
    for (int sign:{-1,1}) {
        auto offset=origin;
        offset[axis]-=extent*sign;
        if (firstRoot(offset,ray.direction,c.radius,t) && t<=hit.distance) {
            auto n=offset+ray.direction*t;
            if (extent==0 || n[axis]*sign>=0) {
                hit.distance=t;
                hit.normal=n;
                found=true;
            }
        }
        if (extent==0) break;
    }
    return found;
}

bool meshHit(const Beam& ray, const Meshe* mesh, Hit& hit)
{
    if (!mesh || !boxHit(ray,mesh->localAABB.minPoint,mesh->localAABB.maxPoint,hit,true)) return false;
    auto& indices=mesh->indices;
    auto& vertices=mesh->vertices;
    for (size_t i=0;i+2<indices.size();i+=3) {
        if (indices[i]>=vertices.size() || indices[i+1]>=vertices.size() || indices[i+2]>=vertices.size()) continue;
        auto& a=vertices[indices[i]];
        auto& b=vertices[indices[i+1]];
        auto& c=vertices[indices[i+2]];
        auto ab=b.position-a.position, ac=c.position-a.position;
        auto p=ray.direction.Cross(ac);
        float det=ab.Dot(p);
        if (std::abs(det)<=1e-7f*std::sqrt(ab.LengthSq()*p.LengthSq())) continue;
        auto offset=ray.origin-a.position;
        float u=offset.Dot(p)/det;
        if (u<0 || u>1) continue;
        auto q=offset.Cross(ab);
        float v=ray.direction.Dot(q)/det;
        if (v<0 || u+v>1) continue;
        float t=ac.Dot(q)/det;
        if (t<0 || t>hit.distance) continue;
        hit.distance=t;
        hit.normal=ab.Cross(ac)*(det>=0 ? 1.f : -1.f);
        hit.triangle=int(i/3);
        hit.uv=a.texCoords*(1-u-v)+b.texCoords*u+c.texCoords*v;
    }
    return hit.triangle>=0;
}

struct Query {
    Beam ray;
    float distance;
    unsigned mask;
    bool triggers;
    int target;
    size_t capacity;
    std::vector<Hit> hits;

    void test(GameObject* o, const float4x4& world,const float4x4* cachedInverse=nullptr)
    {
        auto group=o->GetComponent<ComponentColliders>(COLLIDERS);
        auto renderer=o->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
        auto mesh=meshOf(o);
        if (target==0 ? (!group || !group->active) : (!mesh || !renderer->active)) return;
        if (target==1) {
            auto aabb=bounds(nullptr,mesh,world);
            Hit hit{distance};
            if (boxHit(ray,aabb.minPoint,aabb.maxPoint,hit)) {
                hit.owner=o;
                hits.push_back(hit);
            }
            return;
        }
        auto inverse=cachedInverse ? *cachedInverse : world;
        if (!cachedInverse && !inverse.Inverse(1e-8f)) return;
        // Keeping the transformed direction unnormalized preserves world-distance t.
        Beam local{inverse.TransformPos(ray.origin),inverse.TransformDir(ray.direction)};
        inverse.SetTranslatePart(float3::zero);
        auto record=[&](Hit hit, const QueryCollider* c) {
            hit.owner=o;
            hit.collider=c;
            auto normal=inverse.Transposed().TransformDir(hit.normal);
            float length=normal.Length();
            if (!(length>0)) return;
            hit.normal=normal/length;
            hits.push_back(hit);
        };
        if (target==2) {
            Hit hit{distance};
            if (meshHit(local,mesh,hit)) record(hit,nullptr);
            return;
        }
        for (auto& c:group->entries) {
            if (!c.enabled || (c.trigger && !triggers)) continue;
            Hit hit{distance};
            if (c.shape=="BoxCollider") {
                if (boxHit(local,c.center-c.size*.5f,c.center+c.size*.5f,hit)) record(hit,&c);
            } else if (c.shape=="MeshCollider") {
                if (meshHit(local,mesh,hit)) record(hit,&c);
            } else if (roundedHit(local,c,hit)) record(hit,&c);
        }
    }

    void visit(GameObject* o)
    {
        if (!o || !o->active) return;
        if (mask & (1u<<o->layer))
            if (auto t=o->GetComponent<ComponentTransform>(TRANSFORM))
                test(o,t->GetWorldMatrix().Transposed());
        for (auto child:o->children) visit(child);
    }

    Json run(GameObject* root)
    {
        Json result=Json::array();
        if (distance<0 || !capacity || !mask || !ray.direction.LengthSq()) return result;
        visit(root);
        std::stable_sort(hits.begin(),hits.end(),[](auto& a,auto& b){return a.distance<b.distance;});
        for (auto& h:hits) {
            auto p=ray.at(h.distance);
            result.push_back(Json::array({h.owner->uuid,h.collider ? h.collider->instanceId : "",h.triangle,h.distance,
                p.x,p.y,p.z,h.normal.x,h.normal.y,h.normal.z,h.uv.x,h.uv.y}));
            if (result.size()==capacity) break;
        }
        return result;
    }
};

// Build lazily on the first cast after a mutation. Keep the two target sets
// separate so collider queries never have to visit render-only meshes.
struct SpatialIndex {
    struct Item {
        GameObject* owner;
        float4x4 world;
        AABB box;
        size_t order;
        float4x4 inverse;
        bool invertible;
    };
    struct Branch {
        AABB box;
        size_t first, end, left=0, right=0;
        unsigned layers=0;
    };
    std::vector<Item> items;
    std::vector<Branch> branches;
    GameObject* indexed=nullptr;

    void collect(GameObject* o,bool meshes)
    {
        if (!o->active) return;
        auto group=o->GetComponent<ComponentColliders>(COLLIDERS);
        auto renderer=o->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
        if (meshes ? renderer && renderer->active : group && group->active) {
            auto t=o->GetComponent<ComponentTransform>(TRANSFORM);
            auto mesh=meshOf(o);
            if (t && (!meshes || mesh)) {
                auto world=t->GetWorldMatrix().Transposed();
                AABB box;
                box.SetNegativeInfinity();
                if (meshes) box=bounds(nullptr,mesh,world);
                else for (auto& c:group->entries)
                    if (c.enabled) box.Enclose(bounds(&c,mesh,world));
                if (box.IsFinite()) {
                    auto inverse=world;
                    bool valid=inverse.Inverse(1e-8f);
                    items.push_back({o,world,box,items.size(),inverse,valid});
                }
            }
        }
        for (auto child:o->children) collect(child,meshes);
    }

    size_t build(size_t first,size_t end)
    {
        size_t index=branches.size();
        auto& branch=branches.emplace_back();
        branch.first=first;
        branch.end=end;
        branch.box.SetNegativeInfinity();
        for (size_t i=first;i<end;++i) {
            branch.box.Enclose(items[i].box);
            branch.layers|=1u<<items[i].owner->layer;
        }
        if (end-first>4) {
            auto size=branch.box.Size();
            int axis=size.x>size.y ? 0 : 1;
            if (size.z>size[axis]) axis=2;
            auto middle=first+(end-first)/2;
            std::nth_element(items.begin()+first,items.begin()+middle,items.begin()+end,[axis](auto& a,auto& b){
                return a.box.CenterPoint()[axis]<b.box.CenterPoint()[axis];
            });
            auto left=build(first,middle);
            auto right=build(middle,end);
            branches[index].left=left;
            branches[index].right=right;
        }
        return index;
    }

    void visit(size_t index,Query& query) const
    {
        const auto& branch=branches[index];
        Hit limit{query.distance};
        if (!(query.mask&branch.layers) || !boxHit(query.ray,branch.box.minPoint,branch.box.maxPoint,limit,true)) return;
        if (branch.left) {
            visit(branch.left,query);
            visit(branch.right,query);
            return;
        }
        for (auto i=branch.first;i<branch.end;++i) {
            const auto& item=items[i];
            if (!(query.mask&(1u<<item.owner->layer))) continue;
            if (!boxHit(query.ray,item.box.minPoint,item.box.maxPoint,limit,true)) continue;
            if (query.target!=1 && !item.invertible) continue;
            auto first=query.hits.size();
            query.test(item.owner,item.world,&item.inverse);
            for (auto j=first;j<query.hits.size();++j) {
                query.hits[j].order=item.order;
                if (query.capacity==1) {
                    const auto& hit=query.hits[j];
                    if (hit.distance<query.distance || (hit.distance==query.distance && hit.order<query.hits[0].order))
                        query.hits[0]=hit;
                    query.distance=query.hits[0].distance;
                }
            }
            if (query.capacity==1 && query.hits.size()>1) query.hits.resize(1);
        }
    }

    void run(GameObject* root,Query& query)
    {
        if (indexed!=root) {
            items.clear();
            branches.clear();
            collect(root,query.target!=0);
            if (!items.empty()) build(0,items.size());
            indexed=root;
        }
        if (!branches.empty()) visit(0,query);
        // Preserve scene traversal order for equal distances, including compound colliders.
        auto before=[](const Hit& a,const Hit& b) {
            return a.distance==b.distance ? a.order<b.order : a.distance<b.distance;
        };
        auto& hits=query.hits;
        if (hits.size()>1) std::stable_sort(hits.begin(),hits.end(),before);
    }
};
SpatialIndex indexes[2];

Json describe(GameObject* o,const QueryCollider& c)
{
    return {{"owner",o->uuid},{"shape",c.shape},{"instanceId",c.instanceId}};
}

Json findCollider(GameObject* o, const std::string& id)
{
    if (auto group=o->GetComponent<ComponentColliders>(COLLIDERS))
        for (auto& c:group->entries) if (c.instanceId==id) return describe(o,c);
    for (auto child:o->children) {
        auto result=findCollider(child,id);
        if (!result.is_null()) return result;
    }
    return nullptr;
}
}

void to_json(nlohmann::ordered_json& j, const QueryCollider& c)
{
    j={{"shape",c.shape},{"instanceId",c.instanceId},{"enabled",c.enabled},{"trigger",c.trigger}};
    if (c.shape=="MeshCollider") return;
    j["center"]=vectorJson(c.center);
    if (c.shape=="BoxCollider") j["size"]=vectorJson(c.size);
    else j["radius"]=c.radius;
    if (c.shape=="CapsuleCollider") {
        j["height"]=c.height;
        j["direction"]=c.direction;
    }
}

void from_json(const nlohmann::ordered_json& j, QueryCollider& c)
{
    j.at("shape").get_to(c.shape);
    checkShape(c.shape);
    j.at("instanceId").get_to(c.instanceId);
    j.at("enabled").get_to(c.enabled);
    j.at("trigger").get_to(c.trigger);
    if (c.shape=="MeshCollider") return;
    c.center=vectorValue(j.at("center"));
    if (c.shape=="BoxCollider") c.size=vectorValue(j.at("size"));
    else j.at("radius").get_to(c.radius);
    if (c.shape=="CapsuleCollider") {
        j.at("height").get_to(c.height);
        j.at("direction").get_to(c.direction);
    }
    if (!c.size.IsFinite() || !c.center.IsFinite() || !std::isfinite(c.radius) || !std::isfinite(c.height) ||
        c.size.x<=0 || c.size.y<=0 || c.size.z<=0 || c.radius<=0 || c.height<=0 || c.direction<0 || c.direction>2)
        throw std::runtime_error("Invalid collider dimensions or direction");
}

void ComponentColliders::UpdateGUI()
{
    for (auto it=entries.begin();it!=entries.end();) {
        auto& c=*it;
        ImGui::PushID(c.instanceId.c_str());
        ImGui::SeparatorText(c.shape.c_str());
        ImGui::Checkbox("Enabled",&c.enabled);
        ImGui::SameLine();
        ImGui::Checkbox("Is Trigger",&c.trigger);
        constexpr auto clamp=ImGuiSliderFlags_AlwaysClamp;
        if (c.shape=="MeshCollider") {
            if (!meshOf(owner)) ImGui::TextWrapped("Assign a mesh to this object's Mesh Renderer.");
        } else {
            ImGui::DragFloat3("Center",&c.center.x,.01f);
            if (c.shape=="BoxCollider") ImGui::DragFloat3("Size",&c.size.x,.01f,.0001f,FLT_MAX,"%.4f",clamp);
            else ImGui::DragFloat("Radius",&c.radius,.01f,.0001f,FLT_MAX,"%.4f",clamp);
            if (c.shape=="CapsuleCollider") {
                ImGui::DragFloat("Height",&c.height,.01f,.0001f,FLT_MAX,"%.4f",clamp);
                ImGui::Combo("Direction",&c.direction,"X\0Y\0Z\0");
            }
        }
        bool remove=ImGui::SmallButton("Remove collider");
        ImGui::PopID();
        if (remove) it=entries.erase(it);
        else ++it;
    }
}

namespace PhysicsQueries {
void invalidate()
{
    for (auto& index:indexes) index.indexed=nullptr;
}

int cast(GameObject* root,const Scripts::RayQuery& r,const Scripts::RayResult** results)
{
    if (!root || r.capacity<=0 || r.target<0 || r.target>2) return -1;
    thread_local std::vector<Scripts::RayResult> output;
    thread_local Query query;
    query.ray={{r.origin[0],r.origin[1],r.origin[2]},{r.direction[0],r.direction[1],r.direction[2]}};
    query.distance=r.distance;
    query.mask=unsigned(r.mask);
    query.triggers=r.triggers!=0;
    query.target=r.target;
    query.capacity=size_t(r.capacity);
    query.hits.clear();
    indexes[r.target!=0].run(root,query);
    output.clear();
    for (auto& h:query.hits) {
        auto p=query.ray.at(h.distance);
        output.push_back({h.owner->uuid.c_str(),h.collider ? h.collider->instanceId.c_str() : "",h.distance,
            {p.x,p.y,p.z},{h.normal.x,h.normal.y,h.normal.z},{h.uv.x,h.uv.y},h.triangle});
        if (output.size()==query.capacity) break;
    }
    *results=output.data();
    return int(output.size());
}

QueryCollider& add(GameObject* o, const std::string& shape)
{
    checkShape(shape);
    if (!o->GetComponent(TRANSFORM)) o->CreateComponent(TRANSFORM);
    auto group=o->GetComponent<ComponentColliders>(COLLIDERS);
    if (!group) group=static_cast<ComponentColliders*>(o->CreateComponent(COLLIDERS));
    auto& c=group->entries.emplace_back();
    c.shape=shape;
    c.instanceId=LS_UUID::Generate();
    return c;
}

void primitive(GameObject* o, const std::string& name)
{
    auto& c=add(o,name=="Cube" ? "BoxCollider" : name.ends_with("Sphere") ? "SphereCollider" : "MeshCollider");
    if (auto mesh=meshOf(o); mesh && c.shape!="MeshCollider") {
        c.center=mesh->localAABB.CenterPoint();
        auto size=mesh->localAABB.Size();
        if (size.x>0 && size.y>0 && size.z>0) c.size=size;
        if (c.shape=="SphereCollider") {
            float radius=0;
            for (auto& vertex:mesh->vertices)
                radius=std::max(radius,(vertex.position-c.center).Length());
            if (radius>0) c.radius=radius;
        }
    }
}

bool process(const Json& r, Json& result, GameObject* root, GameObject* owner)
{
    const auto& op=r.at("op");
    const auto& value=r.at("value");
    const auto& key=r.at("key");
    if (op=="layers") result=PlayerAPI::settings().layers;
    else if (op=="cast") {
        Query query{{{value.at(0),value.at(1),value.at(2)}, {value.at(3),value.at(4),value.at(5)}},
            value.at(6),unsigned(value.at(7).get<int>()),value.at(8)==1,value.at(9),value.at(10)};
        result=query.run(root);
    } else if (op=="findCollider") result=findCollider(root,key);
    else if (!owner) return false;
    else if (op=="meshBounds") result=boundsJson(owner,nullptr);
    else if (op=="layer") {
        if (!value.is_null()) {
            int layer=value;
            if (layer<0 || layer>31) throw std::runtime_error("Layer index must be 0 to 31");
            owner->layer=layer;
        }
        result=owner->layer;
    } else if (op=="colliders") {
        if (!value.is_null()) result=describe(owner,add(owner,value));
        else {
            result=Json::array();
            if (auto group=owner->GetComponent<ComponentColliders>(COLLIDERS))
                for (auto& c:group->entries) result.push_back(describe(owner,c));
        }
    } else if (op=="collider" || op=="colliderEnabled") {
        auto group=owner->GetComponent<ComponentColliders>(COLLIDERS);
        if (group) for (auto it=group->entries.begin();it!=group->entries.end();++it) {
            if (key!=it->instanceId) continue;
            if (op=="colliderEnabled") result=it->enabled;
            else if (value.is_null()) {
                result=*it;
                result["bounds"]=boundsJson(owner,&*it);
            } else if (value=="remove") {
                group->entries.erase(it);
                if (group->entries.empty()) owner->DeleteComponent(COLLIDERS);
                result=true;
            } else {
                Json updated=*it;
                updated.update(value);
                if (updated.at("instanceId")!=key || updated.at("shape")!=it->shape)
                    throw std::runtime_error("Cannot change a collider's identity");
                *it=updated.get<QueryCollider>();
                result=true;
            }
            return true;
        }
        if (!value.is_null()) throw std::runtime_error("Collider no longer exists");
        result=nullptr;
    } else return false;
    return true;
}
}
