#include "PrefabEditor.h"
#include "Prefabs.h"
#include "GameObject.h"
#include "ModuleScene.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"
#include "ProjectHistory.h"
#include "ProjectCatalog.h"
#include "EmberPaths.h"
#include "LibraryFiles.h"
#include "ScriptRuntime.h"
#include "WindowCodeEditor.h"
#include "SceneFormat.h"
#include "LSUUID.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace PrefabEditor {
namespace {
using Json = Prefabs::Json;
namespace fs = std::filesystem;
using Projects::fromUtf8;

struct Isolation {
    std::string asset, path, selection, original;
    Json scene, saved;
} edit;
struct SaveDialog {
    std::string root, folder, name;
    bool request = false;
} dialog;

std::function<void(ModuleScene&)> pending;
std::string error;
bool refreshNeeded = false;
bool sceneReplaced = false;

void check(bool valid, const std::string& message)
{
    if (!valid) throw std::runtime_error(message);
}

std::string selection()
{
    auto* selected = SceneProperties::Instance()->GetSelectedGO();
    return selected ? selected->uuid : "";
}

fs::path writable(const std::string& path)
{
    check(path.starts_with("Assets/") && path.ends_with(".prefab") && !Ember::vaultPath(path),
        "Choose a .prefab file inside Assets, outside Ember's Vault.");
    fs::path file;
    for (auto& part : fromUtf8(path)) {
        check(LibraryFiles::ValidName(Projects::utf8(part)),"Invalid prefab path.");
        file /= part;
        auto attrs = GetFileAttributesW(file.c_str());
        check(attrs==INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_REPARSE_POINT),"Choose a folder without symbolic links.");
    }
    return file;
}

std::string sourcePath(const std::string& id)
{
    auto* res = ResourceProperties::Instance()->Find<Resource>(id.c_str());
    check(res && res->GetType()==RESOURCE_TYPE::PREFAB,"Missing prefab " + id);
    return res->GetAssetsFile();
}

void restore(ModuleScene& scene, const Json& rows, const std::string& selected)
{
    auto data = Json{{"GameObjects",rows}}.dump();
    if (!scene.LoadSnapshot(scene.CurrentPath(),data)) throw std::runtime_error(scene.LastError());
    sceneReplaced = true;
    if (auto* object=Scripts::find(scene.Authored(),selected)) object->selected = true;
}

void refresh(ModuleScene& scene)
{
    auto rows = Scripts::snapshot(scene.Authored());
    auto updated = rows;
    Prefabs::refresh(updated,false);
    if (rows!=updated) restore(scene,updated,selection());
}

void verify(const std::string& asset, const Json& source)
{
    Prefabs::resolve(asset,[&](const std::string& id) {
        return id==asset ? source : Prefabs::read(id);
    });
}

void write(const std::string& path, const Json& source, const std::string& expected)
{
    auto file = writable(path);
    auto contents = Json{{"GameObjects",source}}.dump(4);
    if (expected.empty()) {
        check(!fs::exists(file) && !fs::exists(fromUtf8(path+".meta")),"A file with that name already exists.");
        auto temp = file;
        temp += "." + LS_UUID::Generate() + ".tmp";
        GameFiles::write(temp,contents);
        if (!MoveFileW(temp.c_str(),file.c_str())) {
            fs::remove(temp);
            throw std::runtime_error("Cannot create " + path);
        }
    } else {
        check(GameFiles::read(file)==expected,"The prefab changed on disk. Reopen it before saving.");
        GameFiles::replace(file,contents);
    }
    if (auto history=ProjectHistory::current) history->Imported();
}

void create(ModuleScene& scene, const std::string& root, const std::string& folderPath, const std::string& name)
{
    check(LibraryFiles::ValidName(name),"Choose a valid prefab name.");
    auto folder = FileSystemProperties::Instance()->rootFolder;
    auto find = [&](auto& self, ProjectFolder* parent) -> ProjectFolder* {
        if (parent->path==folderPath) return parent;
        for (auto* child : parent->children) if (auto match=self(self,child)) return match;
        return nullptr;
    };
    folder = find(find,folder);
    check(folder && !folder->ReadOnly(),"Choose a writable Library folder.");
    auto object = Scripts::find(scene.Authored(),root);
    check(object && object->parent,"Select a non-root object.");
    auto local = Scripts::snapshot(object);
    local.at(0).erase("Prefab");
    auto source = Prefabs::sourceFor(local);
    auto path = folderPath+"/"+name+".prefab";
    verify("",source);
    write(path,source,"");
    ProjectManager::FolderSystemUpdate(folder);
    auto file = folder->GetFile(path);
    check(file!=nullptr,"Cannot index "+path);
    auto* pool = ResourceProperties::Instance();
    auto asset = std::unique_ptr<Resource>(pool->CreateResource(path,RESOURCE_TYPE::PREFAB));
    asset->SetName(name);
    asset->SetVersion("1");
    asset->Save();
    check(fs::is_regular_file(fromUtf8(path+".meta")),"Cannot save metadata for "+path);
    file->hasMeta = true;
    file->resUuid = asset->GetUUID();
    pool->resources.emplace(file->resUuid,asset.release());
    object->prefab = local.at(0).at("Prefab");
    object->prefab["Asset"] = file->resUuid;
}

void apply(ModuleScene& scene, const std::string& root)
{
    auto object = Scripts::find(scene.Authored(),root);
    check(object && !object->prefab.is_null(),"Missing instance.");
    auto id = object->prefab.at("Asset").get<std::string>();
    check(id!=edit.asset,"Save the current prefab with its toolbar.");
    auto path = sourcePath(id);
    auto previous = GameFiles::read(writable(path));
    check(Prefabs::resolve(id)==object->prefab.at("Base"),"The prefab changed on disk. Refresh the instance before applying.");
    auto local = Scripts::snapshot(object);
    auto source = Prefabs::sourceFor(local);
    verify(id,source);
    write(path,source,previous);
    object->prefab = local.at(0).at("Prefab");
    refresh(scene);
}

Json editingRows(ModuleScene& scene)
{
    auto root = scene.Authored();
    check(root->children.size()==1,"A prefab must contain exactly one root object. Parent extra objects under the prefab root.");
    auto rows = Scripts::snapshot(root->children.front());
    rows.at(0).erase("Parent_UUID");
    for (auto& row : rows) for (auto& c : row.at("Components"))
        if (c.at("Type")==CAMERA) c["Main_camera"] = false;
    return rows;
}

void save(ModuleScene& scene)
{
    auto source = editingRows(scene);
    check(source.at(0).at("UUID")==edit.saved.at(0).at("UUID"),"Keep the original prefab root.");
    check(edit.path==sourcePath(edit.asset),"The prefab moved while editing.");
    verify(edit.asset,source);
    write(edit.path,source,edit.original);
    edit.original = GameFiles::read(writable(edit.path));
    edit.saved = source;
}

void back(ModuleScene& scene)
{
    Prefabs::refresh(edit.scene,false);
    restore(scene,edit.scene,edit.selection);
    scene.editingPrefab = false;
    edit = {};
}

void revert(ModuleScene& scene, const std::string& root, const std::vector<std::string>& keys)
{
    auto rows = Scripts::snapshot(scene.Authored());
    auto local = Prefabs::subtree(rows,root);
    auto source = Prefabs::baseline(local.at(0));
    if (keys.empty()) {
        source.at(0)["Prefab"] = local.at(0).at("Prefab");
        source.at(0)["Prefab"].erase("Warning");
    } else if (keys.size()==1) {
        auto& changed=keys.front();
        auto contains = [&](const Json& branch) {
            return std::ranges::any_of(branch,[&](auto& row){return row.at("UUID")==changed;});
        };
        auto props=Prefabs::properties(local);
        if (contains(source)) {
            auto inherited=Prefabs::properties(Prefabs::subtree(source,changed));
            for (auto& [id,row] : inherited.items()) if (!props.contains(id)) props[id]=row;
        } else {
            auto added=Prefabs::subtree(local,changed);
            for (auto& row : added) props.erase(row.at("UUID").get<std::string>());
        }
        source=Prefabs::hierarchy(std::move(props),root);
    } else {
        Json overrides = Prefabs::properties(local);
        Json base = Prefabs::properties(source);
        auto* current = &overrides;
        auto* original = &base;
        for (size_t i=0; i+1<keys.size(); ++i) {
            current = &current->at(keys[i]);
            original = &original->at(keys[i]);
        }
        auto& key = keys.back();
        if (original->contains(key)) (*current)[key] = original->at(key);
        else current->erase(key);
        source = Prefabs::hierarchy(std::move(overrides),root);
    }
    Prefabs::replace(rows,root,source);
    restore(scene,rows,root);
}

bool differences(const std::string& root, const Json& original, const Json& current,
                 const std::string& label, std::vector<std::string> keys)
{
    if (original==current) return false;
    if (original.is_object() && current.is_object() && keys.back()!="Prefab") {
        bool changed = false;
        auto compare = [&](const std::string& name) {
            auto field = name;
            auto next = keys;
            next.push_back(name);
            auto before = original.contains(name)?original.at(name):Json{};
            auto after = current.contains(name)?current.at(name):Json{};
            const auto& value = after.is_null()?before:after;
            if (keys.back()=="Components" && value.contains("Type"))
                field = ComponentTypeToString(value.at("Type").get<CO_TYPE>());
            if (keys.back()=="Entries" && value.is_object()) field = value.value("className",value.value("shape",name));
            if (value.is_object() && (name=="Components" || name=="Entries" || name=="fields")) field.clear();
            changed |= differences(root,before,after,field.empty()?label:label+" / "+field,std::move(next));
        };
        for (auto& [name,value] : original.items()) compare(name);
        for (auto& [name,value] : current.items()) if (!original.contains(name)) compare(name);
        return changed;
    }
    ImGui::PushID(Json(keys).dump().c_str());
    if (ImGui::SmallButton("Revert")) pending = [root,keys](ModuleScene& scene){revert(scene,root,keys);};
    ImGui::SameLine();
    auto change = original.is_null() ? "+ " : current.is_null() ? "- " : "* ";
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_TextLink),"%s%s",change,label.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopID();
    return true;
}

void overrides(GameObject& object)
{
    auto local = Scripts::snapshot(&object);
    auto source = Prefabs::properties(Prefabs::baseline(local.at(0)));
    local.at(0).erase("Prefab");
    auto rows = Prefabs::properties(local);
    bool changed = false;
    for (auto& [id,row] : rows.items()) {
        auto before = source.contains(id)?source.at(id):Json{};
        changed |= differences(object.uuid,before,row,row.at("Name"),{id});
    }
    for (auto& [id,row] : source.items())
        if (!rows.contains(id)) changed |= differences(object.uuid,row,Json{},row.at("Name"),{id});
    if (!changed) ImGui::TextDisabled("No local overrides");
}
}

void saveAs(GameObject& object, ProjectFolder& folder)
{
    dialog = {object.uuid,folder.path,object.name,true};
}

void open(const std::string& id)
{
    pending = [id](ModuleScene& scene) {
        check(!scene.Locked(),"Close the current prefab or pause Ember before opening another prefab.");
        auto path = sourcePath(id);
        auto original = GameFiles::read(writable(path));
        auto source = Prefabs::resolve(id);
        auto root = LS_UUID::Generate();
        auto rows = Json::array({{{"UUID",root},{"Name","Prefab"},{"Components",Json::array()}}});
        for (auto& node : source) rows.push_back(node);
        rows.at(1)["Parent_UUID"] = root;
        Isolation previous{id,path,selection(),original,Scripts::snapshot(scene.Authored()),source};
        restore(scene,rows,source.at(0).at("UUID"));
        scene.editingPrefab = true;
        edit = std::move(previous);
    };
}

void drop(const char* item, GameObject* parent)
{
    auto* res = ResourceProperties::Instance()->Find<Resource>(item);
    if (!res || res->GetType()!=RESOURCE_TYPE::PREFAB) return;
    pending = [id=res->GetUUID(),owner=parent->uuid](ModuleScene& scene) {
        auto parent = Scripts::find(scene.Authored(),owner);
        check(parent,"Missing prefab parent.");
        if (scene.editingPrefab && parent==scene.Authored() && parent->children.size()==1)
            parent = parent->children.front();
        auto source = Prefabs::resolve(id);
        if (scene.editingPrefab) {
            check(id!=edit.asset,"A prefab cannot contain itself.");
            for (auto& row : source) if (row.contains("Prefab"))
                check(row.at("Prefab").at("Asset")!=edit.asset,"Circular prefab dependency.");
        }
        auto local = Prefabs::instance(id,source,parent->uuid);
        local.at(0).erase("Parent_UUID");
        auto object = SceneFormat::instantiate(local,false);
        SceneProperties::Instance()->UnselectGO();
        object->selected = true;
        parent->AddChildren(object.release());
    };
}

void inspector(GameObject& object)
{
    for (auto* p = &object; p; p = p->parent) {
        if (p->prefab.is_null()) continue;
        ImGui::PushID(p->uuid.c_str());
        auto root = p->uuid;
        try {
            auto id = p->prefab.at("Asset").get<std::string>();
            auto* res = ResourceProperties::Instance()->Find<Resource>(id.c_str());
            bool missing = !res || p->prefab.contains("Missing");
            ImGui::SeparatorText(p==&object ? "Prefab" : "Containing prefab");
            if (res) ImGui::TextWrapped("%s",res->GetAssetsFile().c_str());
            if (missing || p->prefab.contains("Warning")) {
                ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_PlotHistogram),"%s",
                    missing ? "Missing or invalid prefab" : "Prefab changed");
                ImGui::TextWrapped("%s",p->prefab.value(missing?"Missing":"Warning",id).c_str());
            }
            ImGui::BeginDisabled(missing);
            if (ImGui::Button("Apply")) ImGui::OpenPopup("Apply instance");
            bool confirm = false;
            if (ImGui::BeginPopup("Apply instance")) {
                ImGui::Text("Apply all overrides to %s?",res ? res->GetAssetsFile().c_str() : "");
                confirm = ImGui::Button("Apply to source");
                if (confirm) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            if (confirm) pending = [root](ModuleScene& scene){apply(scene,root);};
            ImGui::SameLine();
            if (ImGui::Button("Revert")) pending = [root](ModuleScene& scene){revert(scene,root,{});};
            if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize("Apply   Revert   Open Prefab").x + 30)
                ImGui::SameLine();
            ImGui::BeginDisabled(ScriptUI::scene().editingPrefab);
            if (ImGui::Button("Open Prefab")) open(id);
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            if (ImGui::Button("Unpack")) p->prefab = nullptr;
            ImGui::SameLine();
            if (ImGui::Button("Refresh")) scheduleRefresh();
            if (!p->prefab.is_null() && ImGui::TreeNode("Overrides")) {
                try { overrides(*p); }
                catch (const std::exception& e) { ImGui::TextWrapped("%s",e.what()); }
                ImGui::TreePop();
            }
        } catch (const std::exception& e) { ImGui::TextWrapped("%s",e.what()); }
        ImGui::PopID();
    }
}

void toolbar()
{
    if (!ScriptUI::scene().editingPrefab) return;
    if (ImGui::Button("Back")) ImGui::OpenPopup("Return to scene");
    ImGui::SameLine();
    if (ImGui::Button("Save")) pending = save;
    ImGui::SameLine();
    ImGui::Text("Scene > %s",edit.path.c_str());
    if (ImGui::BeginPopup("Return to scene")) {
        ImGui::TextUnformatted("Return to the scene?");
        if (ImGui::Button("Save and return")) {
            pending = [](ModuleScene& scene){save(scene); back(scene);};
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::Button("Discard unsaved edits")) { pending = back; ImGui::CloseCurrentPopup(); }
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void scheduleRefresh() { refreshNeeded=true; }

void test(ModuleScene& scene)
{
    auto label = "LinkTest-" + LS_UUID::Generate();
    auto* sample = new GameObject(label);
    scene.Authored()->AddChildren(sample);
    sample->AddChildren(new GameObject("Child"));
    auto original = sample->uuid;
    create(scene,original,"Assets",label);
    auto id = sample->prefab.at("Asset").get<std::string>();
    auto loaded = Prefabs::load(id);
    check(loaded.size()==2 && !loaded.at(0).contains("Prefab"),"Unexpected prefab runtime data");
    drop(id.c_str(),scene.Authored());
    std::exchange(pending,{})(scene);
    auto other = selection();
    check(!other.empty() && other!=original,"Prefab placement failed");
    sample->children.front()->name = "Edited";
    apply(scene,original);
    auto second = Scripts::find(scene.Authored(),other);
    check(second && second->children.front()->name=="Edited","Apply did not update second instance");
    second->name = "Override";
    revert(scene,other,{other,"Name"});
    check(Scripts::find(scene.Authored(),other)->name==label,"Individual override revert failed");
    auto* moved = Scripts::find(scene.Authored(),other)->children.front();
    auto movedId = moved->uuid;
    moved->SetParent(scene.Authored());
    revert(scene,other,{});
    check(Scripts::find(scene.Authored(),other)->children.front()->uuid!=movedId &&
        Scripts::find(scene.Authored(),movedId)->parent==scene.Authored(),"Revert reclaimed a detached child");
    open(id);
    std::exchange(pending,{})(scene);
    check(scene.editingPrefab && scene.Authored()->children.size()==1,"Prefab mode did not isolate the hierarchy");
    scene.Authored()->children.front()->name = "From asset";
    save(scene);
    back(scene);
    check(!scene.editingPrefab && Scripts::find(scene.Authored(),other)->name=="From asset" &&
        Scripts::find(scene.Authored(),original)->name=="From asset","Returning from prefab mode lost an instance");
    scene.NewScene();
    puts("PASS prefab creation, placement, apply, revert and isolated editing");
}

bool finish(ModuleScene& scene)
{
    sceneReplaced = false;
    if (dialog.request) { ImGui::OpenPopup("Save as Prefab"); dialog.request=false; }
    if (ImGui::BeginPopupModal("Save as Prefab",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Folder: %s",dialog.folder.c_str());
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputText("Name",&dialog.name);
        ImGui::BeginDisabled(!LibraryFiles::ValidName(dialog.name));
        if (ImGui::Button("Save")) {
            pending = [](ModuleScene& s){create(s,dialog.root,dialog.folder,dialog.name);};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    try {
        if (auto operation=std::exchange(pending,{})) {
            check(!scene.Playing(),"Stop Play before editing prefabs.");
            operation(scene);
        }
        if (refreshNeeded && !scene.Playing()) {
            refreshNeeded = false;
            refresh(scene);
        }
    } catch (const std::exception& e) {
        error = e.what();
        LOG(LOG_TYPE::ERRO,"Prefab: %s",error.c_str());
        ImGui::OpenPopup("Prefab error");
    }
    if (ImGui::BeginPopupModal("Prefab error",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushTextWrapPos(450);
        ImGui::TextUnformatted(error.c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    return sceneReplaced;
}
}
