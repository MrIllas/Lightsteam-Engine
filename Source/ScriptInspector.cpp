#include "Application.h"
#include "WindowCodeEditor.h"
#include "ComponentScript.h"
#include "ScriptRuntime.h"
#include "ModuleScene.h"
#include "ModuleResources.h"
#include "GameObject.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>

namespace ScriptUI {
using namespace Authoring;
namespace {
std::string droppedAsset()
{
    std::string path;
    if (ImGui::BeginDragDropTarget()) {
        if (auto payload=ImGui::AcceptDragDropPayload("ScriptPath")) path=static_cast<const char*>(payload->Data);
        ImGui::EndDragDropTarget();
    }
    return path;
}
void options(const Json& shape,const Json& objects,std::map<std::string,std::string>& items)
{
    auto kind=shape.value("kind","");
    auto type=shape.value("type","");
    if (kind=="resource") {
        for (auto& a:project().assets()) {
            if (a.at("type")==RESOURCE_TYPE::SCRIPT || IsEditorDocument(a.at("type").get<RESOURCE_TYPE>()) ||
                (type=="Lightsteam.Texture" && a.at("type")!=RESOURCE_TYPE::TEXTURE) ||
                (type=="Lightsteam.MaterialAsset" && a.at("type")!=RESOURCE_TYPE::MATERIAL) ||
                (type=="Lightsteam.Prefab" && a.at("type")!=RESOURCE_TYPE::PREFAB) ||
                (type=="Lightsteam.Mesh" && a.at("type")!=RESOURCE_TYPE::MESH)) continue;
            items[a.at("id")]=a.value("path","") + (a.at("type")==RESOURCE_TYPE::MESH ? " / "+a.value("name","") : "");
        }
    } else for (auto& node:objects) {
        auto id=node.value("UUID",""), name=node.value("Name","");
        if (kind=="object") items[id]=name;
        for (auto& c:node.at("Components")) {
            int k=c.at("Type");
            if (kind=="component" && ((type=="Lightsteam.Camera" && k==CAMERA) || (type=="Lightsteam.Transform" && k==TRANSFORM) ||
                (type=="Lightsteam.Material" && k==MATERIAL) || (type=="Lightsteam.MeshRenderer" && k==MESH_RENDERER))) items[id]=name;
            if (kind=="component" && k==COLLIDERS) for (auto& entry:c.at("Entries")) {
                auto shapeName=entry.value("shape","");
                if (type=="Lightsteam.Collider" || type=="Lightsteam."+shapeName)
                    items[entry.at("instanceId")]=name+" / "+shapeName+" "+entry.value("instanceId","").substr(0,8);
            }
            if (kind=="script" && k==SCRIPT) for (auto& entry:c.at("Entries")) {
                auto cls=entry.value("className","");
                if (!project().types().contains(cls)) continue;
                auto& bases=project().types().at(cls).at("bases");
                if (std::find(bases.begin(),bases.end(),type)!=bases.end()) items[entry.at("instanceId")]=name+" / "+cls;
            }
        }
    }
}
bool fieldControl(const char* label,const Json& shape,Json& value,const Json& objects)
{
    bool changed=false;
    auto kind=shape.value("kind","");
    if (kind=="collection") {
        auto count=value.is_array()?value.size():0;
        bool expanded=ImGui::TreeNode((std::string(label)+" ["+std::to_string(count)+"]###list").c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("+")) { value.push_back(shape.at("element").at("initial")); changed=true; }
        ImGui::SameLine();
        if (ImGui::SmallButton("Null")) { value=nullptr; changed=true; }
        if (expanded) {
            for (int i=0;value.is_array() && i<int(value.size());++i) {
                ImGui::PushID(i);
                bool remove=ImGui::SmallButton("-");
                ImGui::SameLine();
                changed|=fieldControl(std::to_string(i).c_str(),shape.at("element"),value[i],objects);
                ImGui::PopID();
                if (remove) { value.erase(value.begin()+i); changed=true; break; }
            }
            ImGui::TreePop();
        }
    } else if (kind=="bool") {
        bool v=value;
        if (ImGui::Checkbox(label,&v)) { value=v; changed=true; }
    } else if (kind=="number") {
        bool slider=shape.value("range",false);
        if (!shape.value("integral",false)) {
            double n=value,lo=shape.value("min",0.),hi=shape.value("max",0.);
            changed=slider ? ImGui::SliderScalar(label,ImGuiDataType_Double,&n,&lo,&hi,"%.3f",ImGuiSliderFlags_AlwaysClamp) :
                ImGui::InputScalar(label,ImGuiDataType_Double,&n);
            if (changed) value=n;
        } else if (shape.at("name")=="UInt64" && !slider) {
            uint64_t n=value;
            if (ImGui::InputScalar(label,ImGuiDataType_U64,&n)) { value=n; changed=true; }
        } else {
            int64_t n=value,lo=shape.value("min",int64_t(0)),hi=shape.value("max",int64_t(0));
            changed=slider ? ImGui::SliderScalar(label,ImGuiDataType_S64,&n,&lo,&hi,nullptr,ImGuiSliderFlags_AlwaysClamp) :
                ImGui::InputScalar(label,ImGuiDataType_S64,&n);
            if (changed) value=n;
        }
    } else if (kind=="string") {
        std::string v=value.is_string()?value.get<std::string>():"";
        if (ImGui::InputText(label,&v)) { value=v; changed=true; }
        ImGui::SameLine();
        if (ImGui::SmallButton("Null")) { value=nullptr; changed=true; }
    } else if (kind=="enum") {
        if (ImGui::BeginCombo(label,value.get<std::string>().c_str())) {
            for (auto& choice:shape.at("choices")) if (ImGui::Selectable(choice.get<std::string>().c_str(),choice==value)) {
                value=choice; changed=true;
            }
            ImGui::EndCombo();
        }
    } else if (kind=="vector") {
        float v[4]{};
        auto& axes=shape.at("axes");
        int i=0;
        for (auto& a:axes) v[i++]=value.at(a.get<std::string>());
        changed=shape.at("name")=="Color" ? ImGui::ColorEdit4(label,v) : ImGui::DragScalarN(label,ImGuiDataType_Float,v,i,.02f);
        i=0;
        if (changed) for (auto& a:axes) value[a.get<std::string>()]=v[i++];
    } else if (kind=="unsupported") ImGui::TextDisabled("%s  Unsupported %s",label,shape.value("type","").c_str());
    else {
        std::map<std::string,std::string> items;
        options(shape,objects,items);
        auto id=value.is_string()?value.get<std::string>():"";
        auto preview=id.empty()?"None":items.contains(id)?items.at(id):"Missing "+id;
        if (ImGui::BeginCombo(label,preview.c_str())) {
            if (ImGui::Selectable("None",id.empty())) { value=nullptr; changed=true; }
            for (auto& [key,name]:items)
                if (ImGui::Selectable((name+"  "+key.substr(0,8)+"##"+key).c_str(),id==key)) { value=key; changed=true; }
            ImGui::EndCombo();
        }
        if (ImGui::BeginDragDropTarget()) {
            if (kind=="resource") {
                if (auto payload=ImGui::AcceptDragDropPayload(shape.at("type")=="Lightsteam.Mesh" ? "MeshCFF" : "ContentBrowserItem")) {
                    value=static_cast<const char*>(payload->Data);
                    changed=true;
                }
            } else if (auto payload=ImGui::AcceptDragDropPayload("Nodes")) {
                std::string object=static_cast<const char*>(payload->Data);
                if (kind=="script" || (kind=="component" && shape.value("type","").ends_with("Collider"))) {
                    for (auto& node:objects) if (node.at("UUID")==object)
                        for (auto& c:node.at("Components")) if (c.at("Type")== (kind=="script"?SCRIPT:COLLIDERS)) {
                            std::string match;
                            for (auto& e:c.at("Entries")) if (items.contains(e.at("instanceId"))) {
                                if (!match.empty()) {
                                    match.clear();
                                    LOG(LOG_TYPE::ATTENTION,"Multiple matches. Choose an instance in the field picker.");
                                    break;
                                }
                                match=e.at("instanceId");
                            }
                            if (!match.empty()) { value=match; changed=true; }
                        }
                } else { value=object; changed=true; }
            }
            ImGui::EndDragDropTarget();
        }
    }
    return changed;
}
}
void inspector(ModuleScene& scene,GameObject& go)
{
    auto& p=project();
    static std::string selectAsset;
    ImGui::SeparatorText("C# behaviours");
    if (scene.Playing()) {
        auto script=go.GetComponent<ComponentScript>(SCRIPT);
        if (!script) return;
        auto ids=Scripts::Json::array();
        for (auto& entry:script->entries) ids.push_back(entry.instanceId);
        auto live=Scripts::invoke({{"op","inspect"},{"ids",std::move(ids)}});
        for (auto& e:script->entries) if (live.contains(e.instanceId)) {
            auto& item=live.at(e.instanceId);
            ImGui::TextWrapped("%s  %s",e.className.c_str(),item.value("failed",false)?"Faulted":item.value("active",false)?"Active":"Inactive");
            for (auto& [key,v]:item.at("values").items()) ImGui::TextWrapped("%s = %s",key.c_str(),v.dump().c_str());
        }
        return;
    }
    if (ImGui::Button("Attach script or drop .cs here")) { selectAsset.clear(); ImGui::OpenPopup("Attach"); }
    mark("Attach");
    auto drop=droppedAsset();
    if (!drop.empty()) { selectAsset=drop; ImGui::OpenPopup("Attach"); }
    if (ImGui::BeginPopup("Attach")) {
        bool any=false;
        for (auto& [name,info]:p.types().items()) if (selectAsset.empty() || info.at("path")==selectAsset) {
            any=true;
            if (ImGui::Selectable(name.c_str())) report(p.attach(scene,go.uuid,name));
            mark(name.c_str());
        }
        if (!any) ImGui::TextDisabled("Compile a concrete Behaviour first.");
        if (ImGui::SmallButton("Compile Scripts")) report(p.compile());
        ImGui::EndPopup();
    }
    if (ImGui::SmallButton("Duplicate hierarchy")) report(p.duplicate(scene,go.uuid));
    auto component=go.GetComponent<ComponentScript>(SCRIPT);
    if (!component) return;
    auto objects=p.inspect(scene).at("objects");
    auto validation=p.validate(objects);
    if (!validation.ok) ImGui::TextWrapped("%s",validation.message().c_str());
    for (auto entry:std::vector<ScriptEntry>(component->entries)) {
        auto id=entry.instanceId;
        auto& name=entry.className;
        ImGui::PushID(id.c_str());
        bool exists=std::ranges::any_of(p.buffers(),[&](auto& d){return d.second.id==entry.assetId;}) && p.types().contains(name) && p.types().at(name).at("assetId")==entry.assetId;
        if (ImGui::Checkbox("##enabled",&entry.enabled)) report(p.change(scene,id,entry.enabled?Change::Enable:Change::Disable));
        ImGui::SameLine();
        bool expanded=ImGui::CollapsingHeader((exists?name:"Missing Script: "+name).c_str(),ImGuiTreeNodeFlags_DefaultOpen);
        if (expanded) {
            if (ImGui::SmallButton("Up")) report(p.change(scene,id,Change::Up));
            ImGui::SameLine();
            if (ImGui::SmallButton("Down")) report(p.change(scene,id,Change::Down));
            ImGui::SameLine();
            if (ImGui::SmallButton("Remove")) report(p.change(scene,id,Change::Remove));
            ImGui::SameLine();
            if (ImGui::SmallButton("Open")) for (auto& [path,d]:p.buffers()) if (d.id==entry.assetId) open(path);
            if (ImGui::BeginCombo("Reassign",name.c_str())) {
                for (auto& [type,info]:p.types().items()) if (ImGui::Selectable(type.c_str())) report(p.change(scene,id,Change::Reassign,type));
                ImGui::EndCombo();
            }
            if (!entry.fields.empty() && ImGui::BeginMenu("Reset override...")) {
                for (auto& [key,_]:entry.fields.items()) if (ImGui::MenuItem(key.c_str()))
                    report(p.resetField(scene,id,key));
                ImGui::EndMenu();
            }
            if (exists) for (auto& [key,f]:p.types().at(name).at("fields").items()) {
                if (f.at("hidden")) continue;
                ImGui::PushID(key.c_str());
                if (f.at("header")!="") ImGui::SeparatorText(f.value("header","").c_str());
                auto v=f.at("default");
                if (entry.fields.contains(key)) {
                    auto& saved=entry.fields.at(key);
                    if (saved.at("type")==f.at("type")) v=saved.at("value");
                    else ImGui::TextWrapped("Saved %s differs. Editing replaces this override.",key.c_str());
                }
                try {
                    if (fieldControl(key.c_str(),f,v,objects)) report(p.setField(scene,id,key,v));
                    mark(key.c_str());
                    if (ImGui::IsItemHovered() && f.at("tooltip")!="") ImGui::SetTooltip("%s",f.value("tooltip","").c_str());
                } catch (const std::exception& e) { ImGui::TextWrapped("%s",e.what()); }
                ImGui::PopID();
            }
        }
        ImGui::PopID();
    }
}
}
