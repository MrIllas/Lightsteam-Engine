#define NOMINMAX
#include "ProjectHistory.h"
#include "PrefabEditor.h"
#include "Application.h"
#include "GameObject.h"
#include "ModuleScene.h"
#include "ModuleResources.h"
#include "ModuleFileSystem.h"
#include "WindowLibrary.h"
#include "WindowCodeEditor.h"
#include "WindowProjectSettings.h"
#include "EmberChat.h"
#include "ProjectCatalog.h"
#include "ProjectFolder.h"
#include "LibraryThumbnails.h"
#include "ScriptRuntime.h"
#include "SceneFormat.h"
#include "ResourceMaterial.h"
#include "ResourceModel.h"
#include "ResourceMesh.h"
#include "Material.h"
#include "Shader.h"
#include "ShaderUniform.h"
#include "LSUUID.h"
#include "ImGui/imgui_internal.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include <Windows.h>
#include <fstream>
#include <algorithm>
#include <ctime>

namespace fs = std::filesystem;
namespace {
using Json = ProjectHistory::Json;
using Values = ProjectHistory::Values;
using Projects::fromUtf8;
using Projects::utf8;
const fs::path indexFile = ".lightsteam/Undo/index.json";
const fs::path activityFile = ".lightsteam/History/activity.jsonl";
const fs::path recoveryFile = ".lightsteam/Undo/recovery.json";

void check(bool valid, const std::string& reason)
{
    if (!valid) throw std::runtime_error(reason);
}

fs::path local(const std::string& path)
{
    check(path.starts_with("Assets/") || path == "BuildSettings.json" ||
        (path.starts_with("Project/Scenes/") && path.ends_with(".sc")), "Invalid history path: "+path);
    fs::path result;
    for (auto& part : fromUtf8(path)) {
        check(LibraryFiles::ValidName(utf8(part)), "Invalid history path: "+path);
        result /= part;
        auto attr = GetFileAttributesW(result.c_str());
        check(attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_REPARSE_POINT), "Linked path: "+path);
    }
    return result;
}

fs::path blob(const Json& value)
{
    auto id=value.at("id").get<std::string>();
    check(id.size()==36 && id.find_first_not_of("0123456789abcdef-")==id.npos,"Invalid backup ID.");
    return fs::path(".lightsteam/Undo/objects")/id;
}

std::string date()
{
    auto now=std::time(nullptr);
    std::tm time{};
    localtime_s(&time,&now);
    char text[32]{};
    std::strftime(text,sizeof(text),"%Y-%m-%d %H:%M:%S",&time);
    return text;
}

Json get(const Values& values,const std::string& path)
{
    auto it=values.find(path);
    return it==values.end()?Json(nullptr):it->second;
}

void diff(Json& changes, const std::string& kind, const Values& before, const Values& after)
{
    auto add=[&](auto& path,Json a,Json b) {
        if (a!=b) changes.push_back({{"kind",kind},{"path",path},{"before",a},{"after",b}});
    };
    for (auto& [path,v]:before) add(path,v,get(after,path));
    for (auto& [path,v]:after) if (!before.contains(path)) add(path,nullptr,v);
}

std::string manualLabel(const Json& change)
{
    auto path=change.at("path").get<std::string>();
    auto& a=change.at("before");
    auto& b=change.at("after");
    if (change.at("kind")=="scene") {
        path=(b.is_null()?a:b).value("Name",path);
        if (!a.is_null() && !b.is_null()) {
            if (a.at("Name")!=b.at("Name")) return "Rename "+a.value("Name","")+" to "+path;
            if (a.value("Parent_UUID","")!=b.value("Parent_UUID","")) return "Reparent "+path;
            if (a.value("Active",true)!=b.value("Active",true))
                return (b.value("Active",true)?"Enable ":"Disable ")+path;
            auto& components=a.at("Components");
            auto& next=b.at("Components");
            if (components.size()!=next.size())
                return (components.size()<next.size()?"Add component to ":"Remove component from ")+path;
            for (size_t i=0;i<components.size();++i) if (components[i]!=next[i]) {
                for (auto key:{"Position","Rotation","Scale","Mesh Uuid","Material Uuid","Entries","Main_camera"})
                    if (next[i].contains(key) && (!components[i].contains(key) || components[i].at(key)!=next[i].at(key))) {
                        std::string field=key;
                        if (field=="Entries") field="scripts";
                        if (field=="Mesh Uuid") field="mesh";
                        if (field=="Material Uuid") field="material";
                        return "Edit "+field+" on "+path;
                    }
            }
        }
    }
    return (a.is_null()?"Create ":b.is_null()?"Delete ":"Edit ")+path;
}

std::string operationLabel(const Json& changes)
{
    auto& first=changes.front();
    if (first.at("kind")=="file" && first.at("after").is_null()) {
        auto source=first.at("path").get<std::string>();
        for (auto& c:changes) if (c.at("kind")=="file" && c.at("before").is_null()) {
            auto dest=c.at("path").get<std::string>();
            if (!dest.ends_with(".meta")) {
                auto from=fromUtf8(source),to=fromUtf8(dest);
                return std::string(from.parent_path()==to.parent_path()?"Rename ":"Move ")+source+" to "+dest;
            }
        }
    }
    return manualLabel(first);
}

Json sceneFiles()
{
    auto result=Json::object();
    if (fs::exists("Project/Scenes")) {
        for (auto& file:fs::recursive_directory_iterator("Project/Scenes")) {
            if (!file.is_regular_file() || _wcsicmp(file.path().extension().c_str(),L".sc")) continue;
            auto path=file.path().generic_u8string();
            std::string key(path.begin(),path.end());
            result[key]={file.last_write_time().time_since_epoch().count(),file.file_size()};
        }
    }
    return result;
}

Values byId(const Json& rows)
{
    Values result;
    for (auto& row:rows) result.emplace(row.at("UUID").get<std::string>(),row);
    return result;
}

void sceneChanges(Json& changes,const std::string& path,const Json& before,const Json& after)
{
    if (before==after) return;
    auto old=byId(before), now=byId(after);
    std::map<std::string,size_t> indices;
    for (size_t i=before.size();i>0;--i) {
        auto id=before[i-1].at("UUID").get<std::string>();
        indices[id]=i-1;
        if (!now.contains(id))
            changes.push_back({{"kind","scene"},{"path",path},{"uuid",id},{"before",before[i-1]},
                {"beforeIndex",i-1},{"after",nullptr}});
    }
    for (size_t i=0;i<after.size();++i) {
        auto id=after[i].at("UUID").get<std::string>();
        if (old.contains(id) && old.at(id)==after[i]) continue;
        changes.push_back({{"kind","scene"},{"path",path},{"uuid",id},{"before",get(old,id)},
            {"beforeIndex",indices[id]},{"afterIndex",i},{"after",after[i]}});
    }
}

// Merge only properties changed by this operation. Arrays with stable identities
// (components and script entries) can contain independent edits by other actors.
Json merge(const Json& live,const Json& from,const Json& to,const std::string& path)
{
    if (from==to) return live;
    if (live==from) return to;
    if (from.is_object() && to.is_object() && live.is_object()) {
        auto result=live;
        for (auto& [k,v]:from.items()) {
            if (to.contains(k) && v==to.at(k)) continue;
            check(live.contains(k),"Conflict at "+path+"/"+k);
            if (!to.contains(k)) {
                check(live.at(k)==v,"Conflict at "+path+"/"+k);
                result.erase(k);
            } else result[k]=merge(live.at(k),v,to.at(k),path+"/"+k);
        }
        for (auto& [k,v]:to.items()) if (!from.contains(k)) {
            check(!live.contains(k),"Conflict at "+path+"/"+k);
            result[k]=v;
        }
        return result;
    }
    if (live.is_array() && from.is_array() && to.is_array() && from.size()==to.size() && live.size()==from.size()) {
        auto result=live;
        for (size_t i=0;i<from.size();++i) {
            for (auto id:{"UUID","instanceId"}) if (from[i].contains(id))
                check(live[i].contains(id) && live[i].at(id)==from[i].at(id),"Conflict at "+path);
            result[i]=merge(live[i],from[i],to[i],path+"/"+std::to_string(i));
        }
        return result;
    }
    throw std::runtime_error("Conflict at "+path+". A later edit would be lost. Resolve it first.");
}

std::string normalized(const fs::path& file)
{
    auto bytes=file.generic_u8string();
    return {bytes.begin(),bytes.end()};
}

bool validId(const std::string& id)
{
    return id.size()==36 && id.find_first_not_of("0123456789abcdef-")==id.npos;
}

bool linked(const fs::path& path)
{
    auto flags=GetFileAttributesW(path.c_str());
    return flags!=INVALID_FILE_ATTRIBUTES && (flags&FILE_ATTRIBUTE_REPARSE_POINT);
}

void syncTrash(const Json& before,const Json& after)
{
    for (auto& [id,row]:after.items()) if (!before.contains(id)) {
        auto folder=fs::path(".lightsteam/Trash")/id;
        check(validId(id) && !linked(folder) && !linked(folder/"files") && !linked(folder/"manifest"),"Invalid trash directory.");
        auto path=row.at("path").get<std::string>();
        fs::create_directories(folder);
        GameFiles::replace(folder/"manifest"/"entry.json",row.dump(2));
        for (auto key:{"file","meta"}) {
            auto file=folder/"files"/local(path+(std::string_view(key)=="meta"?".meta":"")).filename();
            fs::create_directories(file.parent_path());
            if (!fs::exists(file)) fs::copy_file(blob(row.at(key)),file);
        }
    }
    for (auto& [id,row]:before.items()) if (!after.contains(id)) {
        auto folder=fs::path(".lightsteam/Trash")/id;
        check(validId(id) && !linked(folder) && !linked(folder/"files") && !linked(folder/"manifest"),"Invalid trash directory.");
        auto path=row.at("path").get<std::string>();
        for (auto file:{path,path+".meta"}) fs::remove(folder/"files"/local(file).filename());
        fs::remove(folder/"manifest"/"entry.json");
        fs::remove(folder/"files"); fs::remove(folder/"manifest");
        if (fs::exists(folder) && fs::is_empty(folder)) fs::remove(folder);
    }
}
}

ProjectHistory* ProjectHistory::current=nullptr;

ProjectHistory::ProjectHistory(Application& application,WindowLibrary& lib,WindowCodeEditor& editor,WindowProjectSettings& project)
    : app(application),library(lib),code(editor),settings(project)
{
    name="History";
    current=this;
}

ProjectHistory::~ProjectHistory()
{
    if (watch && watch!=INVALID_HANDLE_VALUE) FindCloseChangeNotification(watch);
    if (current==this) current=nullptr;
}

std::string ProjectHistory::Key() const { return std::to_string(actor); }

void ProjectHistory::Load()
{
    for (auto folder:{".lightsteam",".lightsteam/Undo",".lightsteam/Undo/objects",".lightsteam/History",".lightsteam/Trash"}) {
        check(!linked(folder),"History folders cannot be links.");
        fs::create_directories(folder);
    }
    if (!fs::exists(".lightsteam/.gitignore"))
        GameFiles::write(".lightsteam/.gitignore","/History/\n/Undo/\n/Trash/\n");
    state={{"version",1},{"stacks",Json::object()},{"pending",Json::object()}};
    if (fs::exists(indexFile)) {
        state=Json::parse(GameFiles::read(indexFile));
        check(state.at("version")==1 && state.at("stacks").is_object() && state.at("pending").is_object(),"Invalid history index.");
        depth=std::clamp(state.value("depth",100),1,1000);
        taskDepth=std::clamp(state.value("tasks",20),1,100);
        disk=state.at("files").get<Values>();
    }
    std::ifstream input(activityFile);
    for (std::string line;std::getline(input,line);) {
        auto item=Json::parse(line,nullptr,false);
        if (item.is_object()) activity.push_back(std::move(item));
    }
    // A shutdown between the two renames and the index commit must leave a reviewable item.
    bool recovered=false;
    for (auto& dir:fs::directory_iterator(".lightsteam/Trash")) {
        auto folder=dir.path();
        auto id=utf8(folder.filename());
        auto manifest=folder/"manifest"/"entry.json";
        if (!validId(id) || !dir.is_directory() || linked(folder) || linked(folder/"manifest") ||
            linked(folder/"files") || !fs::is_regular_file(manifest) || linked(manifest)) continue;
        auto row=Json::parse(GameFiles::read(manifest));
        auto path=row.at("path").get<std::string>();
        if (row.at("id")!=id || !path.starts_with("Assets/")) continue;
        auto source=local(path);
        auto staged=folder/"files"/source.filename();
        if (!fs::is_regular_file(staged) || linked(staged)) continue;
        auto side=folder/"files"/local(path+".meta").filename();
        if (!fs::exists(side) && !fs::exists(source) && fs::is_regular_file(local(path+".meta")) &&
            fs::is_regular_file(blob(row.at("meta"))) &&
            GameFiles::read(local(path+".meta"))==GameFiles::read(blob(row.at("meta"))))
            fs::copy_file(local(path+".meta"),side);
        if (!fs::is_regular_file(side) || linked(side)) continue;
        if (!fs::exists(blob(row.at("file")))) fs::copy_file(staged,blob(row.at("file")));
        if (!fs::exists(blob(row.at("meta")))) fs::copy_file(side,blob(row.at("meta")));
        if (!state.at("pending").contains(id) && !fs::exists(source)) {
            state["pending"][id]=row;
            Log("Recovered pending deletion",path,row.value("actor","External"));
            recovered=true;
        }
    }
    if (fs::exists(recoveryFile)) recovery=Json::parse(GameFiles::read(recoveryFile));
    watch=FindFirstChangeNotificationW(L"Assets",TRUE,FILE_NOTIFY_CHANGE_FILE_NAME |
        FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
    ResetScene();
    drafts=Drafts();
    materials=Materials();
    if (!state.contains("scenes")) state["scenes"]=sceneFiles();
    if (!fs::exists(indexFile)) { disk=Files(true); Save(); }
    else Refresh();
    if (recovered) Save();
    started=true;
}

void ProjectHistory::Save()
{
    state["depth"]=depth;
    state["tasks"]=taskDepth;
    state["files"]=disk;
    GameFiles::replace(indexFile,state.dump());
}

void ProjectHistory::Collect()
{
    std::set<fs::path> keep;
    auto add=[&](const Json& value){ if (value.is_object() && value.contains("id") && value.at("id")!="") keep.insert(blob(value)); };
    for (auto& [path,v]:disk) add(v);
    for (auto& row:state.at("pending")) { add(row.at("file")); add(row.at("meta")); }
    for (auto& stack:state.at("stacks")) for (auto& group:stack)
        for (auto& c:group.at("changes")) for (auto k:{"before","after"}) {
            if (c.at("kind")=="file") add(c.at(k));
            if (c.at("kind")=="pending" && !c.at(k).is_null()) {
                add(c.at(k).at("file")); add(c.at(k).at("meta"));
            }
        }
    for (auto& f:fs::directory_iterator(".lightsteam/Undo/objects")) {
        auto id=utf8(f.path().filename());
        if (id.size()==36 && id.find_first_not_of("0123456789abcdef-")==id.npos &&
            f.is_regular_file() && !keep.contains(f.path())) fs::remove(f.path());
    }
}

void ProjectHistory::Trim()
{
    for (auto& [key,stack]:state.at("stacks").items()) {
        auto limit=static_cast<size_t>(key=="0"?depth:taskDepth);
        while (stack.size()>limit) {
            if (stack.front().at("applied").get<bool>()) stack.erase(stack.begin());
            else stack.erase(stack.end()-1);
        }
    }
}

void ProjectHistory::Log(std::string event,std::string path,std::string who)
{
    Json item={{"time",date()},{"actor",who.empty()?(actor?"Ember":"User"):who},{"action",event},{"target",path}};
    if (actor) { item["conversation"]=actor; item["task"]=taskLabel; item["details"]=details; }
    std::ofstream out(activityFile,std::ios::app);
    check(bool(out<<item.dump(-1,' ',false,Json::error_handler_t::replace)<<std::endl),"Cannot write project activity.");
    activity.push_back(std::move(item));
}

void ProjectHistory::Record(Json changes,std::string label)
{
    if (changes.empty()) return;
    auto& stack=state["stacks"][Key()];
    if (stack.is_null()) stack=Json::array();
    auto id=actor?taskId:gesture;
    if (id.empty()) id=LS_UUID::Generate();
    auto& list=stack.get_ref<Json::array_t&>();
    std::erase_if(list,[](const Json& group){return group.at("applied")==false;});
    if (stack.empty() || stack.back().at("id")!=id)
        stack.push_back({{"label",actor?taskLabel:label},{"id",id},{"applied",true},{"changes",Json::array()}});
    auto& group=stack.back();
    if (actor && taskLabel!=action) group["label"]=taskLabel;
    std::set<std::string> paths;
    for (auto& change:changes) {
        auto path=change.at("path").get<std::string>();
        if (change.at("kind")=="scene") path+=" / "+manualLabel(change);
        if (!path.ends_with(".meta")) paths.insert(path);
        group["changes"].push_back(std::move(change));
    }
    std::string targets;
    for (auto& path:paths) targets+=(targets.empty()?"":", ")+path;
    Trim();
    Save();
    Log(action.empty()?label:action,targets);
    Collect();
}

void ProjectHistory::Invalidate(const std::set<std::string>& paths)
{
    for (auto& stack:state.at("stacks")) {
        auto& list=stack.get_ref<Json::array_t&>();
        std::erase_if(list,[&](const Json& group){
            for (auto& change:group.at("changes"))
                if (paths.contains(change.at("path").get<std::string>())) return true;
            return false;
        });
    }
}

void ProjectHistory::Forget(int chat)
{
    if (!started || chat<=0) return;
    Perform([&]{state["stacks"].erase(std::to_string(chat)); Save(); Collect();});
}

void ProjectHistory::Protect(const std::string& path)
{
    check(started,"History is not ready.");
    for (auto& [file,v]:disk) if (LibraryFiles::Contains(path,file) && v.is_object() && v.at("id")=="") {
        auto source=local(file);
        check(fs::file_size(source)==v.at("size") && fs::last_write_time(source).time_since_epoch().count()==v.at("stamp"),
            "The asset changed outside the editor. Refresh before continuing.");
        auto copy=v;
        copy["id"]=LS_UUID::Generate();
        fs::copy_file(source,blob(copy));
        v=copy;
    }
}

ProjectHistory::Values ProjectHistory::Files(bool baseline)
{
    Values result;
    auto scan=[&](const fs::path& path) {
        auto key=normalized(path);
        if (fs::is_directory(path)) { result[key]="folder"; return; }
        if (!fs::is_regular_file(path) || path.extension()==L".tmp") return;
        auto stamp=fs::last_write_time(path).time_since_epoch().count();
        auto size=fs::file_size(path);
        auto old=get(disk,key);
        if (old.is_object() && old.at("size")==size) {
            if (old.at("stamp")==stamp || (old.at("id")!="" && fs::exists(blob(old)) &&
                GameFiles::read(path)==GameFiles::read(blob(old)))) {
                result[key]=old;
                return;
            }
        }
        auto ext=utf8(path.extension());
        auto type=ModuleResources::GetResourceType(ext.empty()?ext:ext.substr(1));
        // Existing imported binaries need a copy only when moved or deleted.
        bool lazy=baseline && (type==RESOURCE_TYPE::MODEL || type==RESOURCE_TYPE::TEXTURE ||
            type==RESOURCE_TYPE::MESH || (type==RESOURCE_TYPE::UNKNOWN && ext!=".meta"));
        Json file={{"id",lazy?"":LS_UUID::Generate()},{"stamp",stamp},{"size",size}};
        if (!lazy) fs::copy_file(path,blob(file));
        result[key]=file;
    };
    if (fs::is_directory("Assets") && !linked("Assets")) {
        for (auto it=fs::recursive_directory_iterator("Assets");it!=fs::recursive_directory_iterator();++it) {
            if (linked(it->path())) { it.disable_recursion_pending(); continue; }
            scan(it->path());
        }
    }
    if (fs::exists("BuildSettings.json") && !linked("BuildSettings.json")) scan("BuildSettings.json");
    return result;
}

ProjectHistory::Values ProjectHistory::Drafts() const
{
    Values result;
    for (auto& [path,d]:Authoring::project().buffers()) if (d.dirty()) result[path]=d.text;
    for (auto& [path,tab]:code.tabs) if (!tab.IsScript() && tab.fileDirty) result[path]=tab.Text();
    return result;
}

ProjectHistory::Values ProjectHistory::Materials() const
{
    Values result;
    for (auto res:ResourceProperties::Instance()->GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL)) {
        auto m=res->GetMaterial();
        if (!m || !res->GetAssetsFile().starts_with("Assets/")) continue;
        auto& v=result[res->GetAssetsFile()];
        v["Name"]=m->name;
        v["UUID"]=m->uuid;
        if (auto shader=m->GetShader()) v["Shader Uuid"]=m->missingShader.empty()?shader->uuid:m->missingShader;
        for (auto& u:m->SerializedUniforms()) {
            auto name=u.value("Name","");
            if (name!="LssTime" && name!="Projection" && name!="View" && name!="Model") v["Uniforms"].push_back(u);
        }
    }
    return result;
}

void ProjectHistory::ResetScene()
{
    generation=app.scene->generation;
    scene=app.scene->Path(true);
    saved=objects=Scripts::snapshot(app.scene->Authored());
    if (scene.empty()) scene="untitled-"+objects.at(0).at("UUID").get<std::string>();
    externalScene=fs::is_regular_file(scene)?GameFiles::read(scene):"";
    declinedScene.reset();
    if (recovery.is_null()) RememberCursor();
}

bool ProjectHistory::Dirty() const { return started && objects!=saved; }

void ProjectHistory::CheckSettings() const
{
    if (!started) return;
    auto last=get(disk,"BuildSettings.json");
    check(last.is_null()?!fs::exists("BuildSettings.json"):
        fs::exists("BuildSettings.json") && GameFiles::read("BuildSettings.json")==GameFiles::read(blob(last)),
        "BuildSettings.json has changed on disk. Reload it before saving.");
}

void ProjectHistory::CheckSave(const std::string& path)
{
    if (!started) return;
    if (path!=scene) return;
    auto data=fs::exists(local(path))?GameFiles::read(local(path)):"";
    check(data==externalScene,"Scene changed outside Lightsteam. Refresh before saving "+path);
}

void ProjectHistory::Saved(const std::string& path)
{
    if (!started || !path.starts_with("Project/Scenes/")) return;
    if (scene!=path) {
        if (scene.starts_with("untitled-"))
            for (auto& stack:state["stacks"]) for (auto& group:stack)
                for (auto& c:group["changes"]) if (c.at("path")==scene) c["path"]=path;
        scene=path;
    }
    saved=Scripts::snapshot(app.scene->Authored());
    externalScene=GameFiles::read(local(path));
    declinedScene.reset();
    RememberCursor();
    state["scenes"][path]={fs::last_write_time(local(path)).time_since_epoch().count(),fs::file_size(local(path))};
    Log("Save scene",path);
    Save();
    StoreRecovery();
}

void ProjectHistory::StoreRecovery()
{
    if (!recovery.is_null() || closing) return;
    if (!Dirty() && drafts.empty()) { fs::remove(recoveryFile); return; }
    Json snapshot={{"path",scene},{"drafts",drafts}};
    if (Dirty()) { snapshot["objects"]=objects; snapshot["base"]=externalScene; }
    GameFiles::replace(recoveryFile,snapshot.dump());
}

void ProjectHistory::Capture(bool force)
{
    if (!started || app.scene->Playing() || app.scene->editingPrefab || !recovery.is_null()) return;
    Json changes=Json::array();
    if (generation!=app.scene->generation) {
        if (Dirty()) { RevertCursor(scene); Save(); }
        ResetScene();
        Log(app.scene->CurrentPath().empty()?"New scene":"Open scene",scene);
        StoreRecovery();
    }
    bool files=imported || force || !watch || watch==INVALID_HANDLE_VALUE ||
        WaitForSingleObject(watch,0)==WAIT_OBJECT_0;
    if (!files) {
        auto settingsValue=get(disk,"BuildSettings.json");
        files=fs::exists("BuildSettings.json")!=!settingsValue.is_null() ||
            (!settingsValue.is_null() && settingsValue.at("stamp")!=fs::last_write_time("BuildSettings.json").time_since_epoch().count());
    }
    if (files) {
        if (watch && watch!=INVALID_HANDLE_VALUE) FindNextChangeNotification(watch);
        auto& pool=*ResourceProperties::Instance();
        if (pool.requestFullFolderFileCheck || pool.requestFolderFileCheck)
            app.resources->FolderFileCheck(FileSystemProperties::Instance()->rootFolder,true);
        auto now=Files();
        diff(changes,"file",disk,now);
        disk=std::move(now);
        imported=false;
    }
    auto buffers=Drafts();
    bool draftChanged=drafts!=buffers;
    if (actor) diff(changes,"draft",drafts,buffers);
    drafts=std::move(buffers);
    if (!force && !actor && (ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0)) && changes.empty()) {
        if (draftChanged) StoreRecovery();
        return;
    }
    auto* ctx=ImGui::GetCurrentContext();
    if (!force && !actor && changes.empty() && !draftChanged && gesture.empty() &&
        !ctx->ActiveIdPreviousFrame && !ctx->IO.MouseReleased[0] && !ctx->IO.MouseReleased[1] &&
        ctx->InputEventsTrail.empty() && !ctx->LastItemData.StatusFlags) return;
    auto rows=Scripts::snapshot(app.scene->Authored());
    sceneChanges(changes,scene,objects,rows);
    objects=std::move(rows);
    auto mats=Materials();
    for (auto& [path,v]:mats) if (materials.contains(path) && v!=materials.at(path))
        changes.push_back({{"kind","material"},{"path",path},{"before",materials.at(path)},{"after",v}});
    materials=std::move(mats);
    if (!changes.empty()) {
        auto label=operationLabel(changes);
        if (!actor && ImGui::IsMouseDown(0) && gesture.empty()) gesture=LS_UUID::Generate();
        Record(std::move(changes),label);
        StoreRecovery();
    } else if (draftChanged) StoreRecovery();
    if (!ImGui::IsMouseDown(0)) gesture.clear();
}

void ProjectHistory::Task(const Ember::Conversation& chat,const Ember::Step& step,bool begin)
{
    if (!started) return;
    if (!begin) {
        Perform([&]{Capture(!step.started || step.action=="import_asset");});
        actor=0; action.clear(); taskId.clear(); taskLabel.clear(); details=nullptr;
        return;
    }
    if (chat.turns.empty()) return;
    auto first=chat.task?chat.task->first:chat.turns.size()-1;
    if (ImGui::IsAnyItemActive()) Capture(true);
    actor=chat.id;
    action=step.action;
    taskId=std::to_string(first);
    taskLabel=chat.task?chat.task->title:step.action;
    if (!chat.task && step.args.contains("path") && step.args.at("path").is_string())
        taskLabel+=" "+step.args.at("path").get<std::string>();
    if (Ember::sensitiveText(taskLabel)) taskLabel=action;
    auto reason=chat.task?chat.task->title:(step.args.contains("reason") && step.args.at("reason").is_string()?step.args.at("reason").get<std::string>():std::string{});
    if (reason.empty()) reason=taskLabel;
    if (Ember::sensitiveText(reason)) reason=action;
    details={{"chat",Ember::sensitiveText(chat.label())?"Private":chat.label()},{"model",chat.turns.back().modelName},{"reason",reason},{"taskId",taskId}};
}

void ProjectHistory::CheckDisk()
{
    if (!started || app.scene->Playing() || app.scene->editingPrefab || !confirm.empty() || !recovery.is_null()) return;
    auto& io=ImGui::GetIO();
    bool gained=focused==false && !io.AppFocusLost;
    focused=!io.AppFocusLost;
    if (imported) { Authoring::project().refresh(); Capture(true); return; }
    if (gained || ImGui::GetTime()>=poll ||
        (watch && watch!=INVALID_HANDLE_VALUE && WaitForSingleObject(watch,0)==WAIT_OBJECT_0)) {
        poll=ImGui::GetTime()+2;
        Refresh();
    }
}

void ProjectHistory::Refresh()
{
    if (app.scene->Playing()) return;
    if (watch && watch!=INVALID_HANDLE_VALUE) FindNextChangeNotification(watch);
    auto now=Files(true);
    Json changes=Json::array();
    diff(changes,"file",disk,now);
    std::set<std::string> paths;
    for (auto& c:changes) {
        auto path=c.at("path").get<std::string>();
        paths.insert(path);
        if (path.ends_with(".meta")) paths.insert(path.substr(0,path.size()-5));
        else Log(c.at("before").is_null()?"Added":c.at("after").is_null()?"Removed":"Modified",path,"External");
    }
    if (!paths.empty()) {
        Reload(paths);
        for (auto& path : paths) if (path.ends_with(".prefab")) PrefabEditor::scheduleRefresh();
        Invalidate(paths);
        disk=std::move(now);
        disk=Files();
        Save();
        Collect();
    }
    auto scenes=sceneFiles();
    auto& known=state["scenes"];
    if (known!=scenes) {
        std::set<std::string> changed;
        for (auto& [path,value]:known.items()) if (path!=scene && !scenes.contains(path)) {
            Log("Scene removed",path,"External");
            changed.insert(path);
        }
        for (auto& [path,value]:scenes.items()) if (path!=scene && (!known.contains(path) || known.at(path)!=value)) {
            Log(known.contains(path)?"Scene changed":"Scene added",path,"External");
            changed.insert(path);
        }
        known=scenes;
        if (!changed.empty()) Invalidate(changed);
        Save();
    }
    if (!scene.starts_with("Project/Scenes/")) return;
    auto content=fs::exists(local(scene))?GameFiles::read(local(scene)):"";
    if (content==externalScene) { declinedScene.reset(); return; }
    if (content==declinedScene || !confirm.empty()) return;
    declinedScene=content;
    Log(content.empty()?"Scene removed":"Scene changed",scene,"External");
    Ask("Scene changed on disk",scene+" changed outside Lightsteam. Reload it and discard local edits? Cancel keeps the open scene. Use Save As to preserve it.",[this] {
        if (!app.scene->LoadScene(scene)) throw std::runtime_error(app.scene->LastError());
        Invalidate({scene}); ResetScene(); Save(); StoreRecovery();
    });
}

void ProjectHistory::Fail(const std::string& reason)
{
    error=reason;
    LOG(LOG_TYPE::ERRO,"History: %s",reason.c_str());
}

void ProjectHistory::Perform(std::function<void()> operation)
{
    try { operation(); }
    catch (const std::exception& e) { Fail(e.what()); }
}

void ProjectHistory::Begin()
{
    Perform([&]{
        if (failed) return;
        if (!started) {
            try { Load(); }
            catch (...) { failed=true; throw; }
        }
        CheckDisk();
    });
}

void ProjectHistory::End()
{
    if (PrefabEditor::finish(*app.scene)) generation=app.scene->generation;
    Perform([&]{Capture(false);});
    Dialogs();
}

void ProjectHistory::ReplaceScene(const std::string& path,const Json& rows)
{
    auto content=Json{{"GameObjects",rows}}.dump();
    auto selected=SceneProperties::Instance()->GetSelectedGO();
    auto selection=selected?selected->uuid:"";
    auto file=path.starts_with("untitled-")?"":path;
    if (!file.empty()) local(file);
    if (!app.scene->LoadSnapshot(file,content)) throw std::runtime_error(app.scene->LastError());
    generation=app.scene->generation;
    if (!selection.empty()) if (auto* item=Scripts::find(app.scene->Authored(),selection)) item->selected=true;
    scene=path;
    objects=Scripts::snapshot(app.scene->Authored());
}

void ProjectHistory::Reload(const std::set<std::string>& paths)
{
    if (paths.empty()) return;
    auto& pool=*ResourceProperties::Instance();
    auto& root=*FileSystemProperties::Instance()->rootFolder;
    std::set<std::string> assets;
    bool scripts=false, render=false;
    for (auto path:paths) {
        if (path=="BuildSettings.json") {
            if (!settings.dirty) { settings.loaded=false; settings.Load(); }
            else {
                settings.dirty=false;
                settings.loaded=false;
                settings.report("BuildSettings.json changed externally. Reload to discard local changes.",true);
                Fail("BuildSettings.json changed while you were editing settings. Use Retry loading to reload from disk.");
            }
            continue;
        }
        if (!path.starts_with("Assets/")) continue;
        if (path.ends_with(".meta")) path.resize(path.size()-5);
        assets.insert(path);
        auto ext=utf8(local(path).extension());
        auto type=ModuleResources::GetResourceType(ext.empty()?ext:ext.substr(1));
        scripts|=type==RESOURCE_TYPE::SCRIPT;
        render|=type==RESOURCE_TYPE::MODEL || type==RESOURCE_TYPE::MATERIAL ||
            type==RESOURCE_TYPE::SHADER || type==RESOURCE_TYPE::TEXTURE;
        if (auto tab=code.tabs.find(path);tab!=code.tabs.end() && !tab->second.IsScript()) {
            auto& doc=tab->second;
            if (doc.fileDirty) Fail("External change to "+path+". Your unsaved buffer was kept. Resolve it before saving.");
            else if (!fs::is_regular_file(local(path))) code.tabs.erase(tab);
            else {
                doc.editor.SetText(GameFiles::read(local(path)));
                doc.savedText=doc.Text();
                doc.modified=false;
                if (doc.kind==WindowCodeEditor::Tab::Kind::Json) doc.ValidateJson();
            }
        }
    }
    if (assets.empty()) return;
    auto view=library.currentFolder->path;
    library.dragged.clear(); library.dropFolder=library.nextFolder=nullptr;
    library.rename={}; library.newFileData={}; library.grid.clear(); library.gridDirty=true;
    library.ClearSelection();
    auto rows=render?Scripts::snapshot(app.scene->Authored()):Json{};
    auto live=render?Materials():Values{};
    if (render) {
        auto blank=Json::array({{{"UUID",LS_UUID::Generate()},{"Name","Root"},{"Components",Json::array()}}});
        ReplaceScene(scene,blank);
    }
    try {
        auto release=[&](Resource* res) {
            pool.resources.erase(res->GetUUID());
            library.thumbnails.Remove(res->GetUUID());
            res->CleanInstance();
            delete res;
        };
        auto refresh=[&](auto& self,ProjectFolder& folder)->void {
            std::erase_if(folder.projectItem,[&](ProjectItem* item) {
                if (!assets.contains(item->path)) return false;
                if (auto* res=library.FindResource(*item)) {
                    if (auto model=dynamic_cast<ResourceModel*>(res))
                        for (auto* mesh:model->meshes) release(mesh);
                    auto cache=res->GetProjectFile();
                    if (fs::exists(local(item->path)) && !cache.empty() && cache.starts_with("Project/") &&
                        !cache.contains("..") && !cache.contains(':') && !cache.contains('\\') &&
                        !cache.starts_with("Project/Scenes/") && res->GetType()!=RESOURCE_TYPE::MODEL &&
                        !IsEditorDocument(res->GetType()) && cache.contains(res->GetUUID())) {
                        if (res->GetType()==RESOURCE_TYPE::MATERIAL || res->GetType()==RESOURCE_TYPE::SHADER ||
                            res->GetType()==RESOURCE_TYPE::TEXTURE) app.resources->ImportFile(res);
                    }
                    release(res);
                }
                delete item;
                return true;
            });
            std::erase_if(folder.children,[&](ProjectFolder* child){
                if (!assets.contains(child->path) || fs::exists(local(child->path))) return false;
                delete child; return true;
            });
            ProjectManager::FolderSystemUpdate(&folder);
            if (folder.path==view) library.currentFolder=&folder;
            for (auto* child:folder.children)
                if (std::ranges::any_of(assets,[&](auto& path){return LibraryFiles::Contains(child->path,path);}))
                    self(self,*child);
        };
        library.currentFolder=&root;
        refresh(refresh,root);
        library.fsInstance->currentFolder=library.currentFolder;
        app.resources->FolderFileCheck(&root,true);
        if (scripts) {
            auto result=Authoring::project().refresh();
            check(result.ok,result.message());
        }
    } catch (...) {
        if (render) ReplaceScene(scene,rows);
        throw;
    }
    if (render) {
        ReplaceScene(scene,rows);
        for (auto& [path,value]:live) if (!assets.contains(path)) {
            auto* res=pool.Find<ResourceMaterial>(value.at("UUID").get<std::string>().c_str());
            if (!res || !res->GetMaterial()) continue;
            nlohmann::JsonData data;
            data.data=value;
            res->GetMaterial()->Load(data);
        }
    }
    materials=Materials();
}

void ProjectHistory::SetDraft(const std::string& path,const Json& value)
{
    local(path);
    auto& project=Authoring::project();
    if (project.buffers().contains(path)) {
        auto& doc=project.buffers().at(path);
        auto result=project.edit(path,doc.revision,value.is_null()?doc.disk:value.get<std::string>());
        check(result.ok,result.message());
        return;
    }
    if (value.is_null()) { code.tabs.erase(path); return; }
    if (!code.tabs.contains(path)) {
        if (Ember::documentFile(path)) code.DocumentTab(path);
        else {
            auto meta=Json::parse(GameFiles::read(local(path+".meta")));
            code.OpenShader(meta.at("UUID"));
        }
    }
    auto& tab=code.tabs.at(path);
    tab.editor.SetText(value.get<std::string>());
    tab.fileDirty=true;
}

void ProjectHistory::Write(const Values& values)
{
    for (auto& [path,value]:values) {
        auto file=local(path);
        if (value.is_object())
            check(fs::is_regular_file(blob(value)) && fs::file_size(blob(value))==value.at("size"),
                "Recovery data is unavailable for "+path);
    }
    for (auto it=values.rbegin();it!=values.rend();++it) if (it->second.is_null()) {
        auto file=local(it->first);
        if (fs::exists(file)) fs::remove(file);
    }
    for (auto& [path,value]:values) {
        auto file=local(path);
        if (value=="folder") fs::create_directories(file);
        else if (!value.is_null()) {
            GameFiles::replace(file,GameFiles::read(blob(value)));
            fs::last_write_time(file,fs::file_time_type(fs::file_time_type::duration(value.at("stamp").get<int64_t>())));
        }
    }
}

std::string ProjectHistory::Review(const std::string& path)
{
    check(path.starts_with("Assets/") && !path.ends_with(".meta") && fs::is_regular_file(local(path)),"Select a project asset.");
    check(!Drafts().contains(path),"Save or discard edits before deleting "+path);
    auto meta=Json::parse(GameFiles::read(local(path+".meta")));
    std::set<std::string> ids{meta.at("UUID").get<std::string>()};
    if (meta.contains("Model Meshes")) for (auto& mesh:meta.at("Model Meshes")) ids.insert(mesh.at("Uuid"));
    auto refers=[&](auto& self,const Json& data)->bool {
        if (data.is_string()) return ids.contains(data.get<std::string>());
        if (data.is_structured()) for (auto& v:data) if (self(self,v)) return true;
        return false;
    };
    std::set<std::string> hits;
    auto inspect=[&](const std::string& title,const Json& rows) {
        for (auto& row : rows)
            if (row.contains("Prefab") && ids.contains(row.at("Prefab").at("Asset").get<std::string>()))
                hits.insert(title+" / "+row.value("Name","")+" / Prefab");
        for (auto& row:rows) for (auto& component:row.at("Components"))
            if (refers(refers,component)) {
                std::string label="Component "+std::to_string(component.at("Type").get<int>());
                if (component.contains("Entries")) label="Script";
                if (component.contains("Mesh Uuid")) label="Mesh";
                if (component.contains("Material Uuid")) label="Material";
                hits.insert(title+" / "+row.value("Name","")+" / "+label);
            }
    };
    inspect(scene+" (open)",Scripts::snapshot(app.scene->Authored()));
    for (auto root:{"Project/Scenes","Assets"}) if (fs::is_directory(root)) {
        for (auto it=fs::recursive_directory_iterator(root);it!=fs::recursive_directory_iterator();++it) {
            if (linked(it->path())) { it.disable_recursion_pending(); continue; }
            auto file=normalized(it->path());
            auto ext=it->path().extension();
            if (file==path || !it->is_regular_file()) continue;
            if (!_wcsicmp(ext.c_str(),L".sc") || !_wcsicmp(ext.c_str(),L".prefab"))
                inspect(file,Json::parse(GameFiles::read(it->path())).at("GameObjects"));
            else if (!_wcsicmp(ext.c_str(),L".material") || !_wcsicmp(ext.c_str(),L".mat")) {
                if (refers(refers,Json::parse(GameFiles::read(it->path())))) hits.insert(file);
            }
        }
    }
    for (auto& [file,data]:Materials()) if (file!=path && refers(refers,data)) hits.insert(file+" (open)");
    if (fs::exists("BuildSettings.json") && refers(refers,Json::parse(GameFiles::read("BuildSettings.json"))))
        hits.insert("Build Settings");
    std::string result="Move "+path+" to Pending Deletions?";
    if (!hits.empty()) {
        result+="\n\nReferences will appear as missing until restored or reassigned:";
        for (auto& hit:hits) result+="\n  "+hit;
    } else result+="\nNo serialized references found.";
    return result+"\nRuntime lookups in code may still depend on this asset.";
}

void ProjectHistory::RequestDelete(const std::string& path)
{
    Perform([&]{
        check(!app.scene->editingPrefab,"Return to the scene before deleting project assets.");
        check(started,"Project history is unavailable.");
        Capture(true);
        auto review=Review(path);
        auto original=get(disk,path);
        auto revision=fs::last_write_time(local(path));
        auto metadata=GameFiles::read(local(path+".meta"));
        Ask("Delete asset",review,[this,path,review,original,revision,metadata]{
            check(fs::last_write_time(local(path))==revision && metadata==GameFiles::read(local(path+".meta")),
                "Asset changed. Review deletion again.");
            check(Review(path)==review && get(disk,path)==original,"Asset or references changed. Review deletion again.");
            Delete(path);
        });
    });
}

void ProjectHistory::Delete(const std::string& path)
{
    check(started,"Project history is unavailable.");
    check(!app.scene->Playing(),"Stop Play before deleting assets.");
    Review(path);
    Capture(true);
    Protect(path);
    auto meta=path+".meta";
    auto file=disk.at(path), side=disk.at(meta);
    check(GameFiles::read(local(path))==GameFiles::read(blob(file)) &&
        GameFiles::read(local(meta))==GameFiles::read(blob(side)),"File changed. Refresh first.");
    auto id=LS_UUID::Generate();
    Json row={{"id",id},{"path",path},{"time",date()},{"actor",actor?"Ember":"User"},{"file",file},{"meta",side}};
    auto folder=fs::path(".lightsteam/Trash")/id;
    check(fs::create_directory(folder),"Cannot reserve a trash folder.");
    GameFiles::write(folder/"manifest"/"entry.json",row.dump(2));
    fs::create_directory(folder/"files");
    auto dest=folder/"files"/local(path).filename();
    auto sidecar=folder/"files"/local(meta).filename();
    fs::rename(local(path),dest);
    try {
        fs::rename(local(meta),sidecar);
        Reload({path});
    } catch (...) {
        fs::rename(dest,local(path));
        if (fs::exists(sidecar)) fs::rename(sidecar,local(meta));
        fs::remove(folder/"manifest"/"entry.json"); fs::remove(folder/"manifest"); fs::remove(folder/"files"); fs::remove(folder);
        throw;
    }
    disk.erase(path); disk.erase(meta);
    state["pending"][id]=row;
    Json changes=Json::array();
    diff(changes,"file",{{path,file},{meta,side}},{});
    diff(changes,"pending",{},{{path,row}});
    Record(std::move(changes),"Delete "+path);
}

void ProjectHistory::Restore(const std::string& id)
{
    auto row=state.at("pending").at(id);
    auto path=row.at("path").get<std::string>();
    auto side=local(path+".meta");
    check(!fs::exists(local(path)) && (!fs::exists(side) || GameFiles::read(side)==GameFiles::read(blob(row.at("meta")))),
        "Restore blocked. A file already uses "+path);
    Values values={{path,row.at("file")}};
    if (!fs::exists(side)) values[path+".meta"]=row.at("meta");
    try { Write(values); Reload({path}); }
    catch (...) {
        Values rollback;
        for (auto& [file,v]:values) rollback[file]=nullptr;
        Write(rollback);
        throw;
    }
    disk.insert(values.begin(),values.end());
    state["pending"].erase(id);
    Json changes=Json::array();
    diff(changes,"file",{},values);
    diff(changes,"pending",{{path,row}},{});
    Record(std::move(changes),"Restore "+path);
    syncTrash(Json{{id,row}},Json::object());
}

void ProjectHistory::Purge(const std::string& id)
{
    auto row=state.at("pending").at(id);
    auto path=row.at("path").get<std::string>();
    auto metadata=Json::parse(GameFiles::read(blob(row.at("meta"))));
    auto uuid=metadata.at("UUID").get<std::string>();
    std::set<std::string> affected{path,path+".meta"};
    for (auto& stack:state.at("stacks")) for (auto& group:stack) for (auto& c:group.at("changes")) {
        auto file=c.at("path").get<std::string>();
        if (c.at("kind")!="file" || !file.ends_with(".meta")) continue;
        for (auto key:{"before","after"}) if (c.at(key).is_object()) {
            auto side=Json::parse(GameFiles::read(blob(c.at(key))),nullptr,false);
            if (side.is_object() && side.value("UUID","")==uuid) {
                affected.insert(file);
                affected.insert(file.substr(0,file.size()-5));
            }
        }
    }
    Invalidate(affected);
    state["pending"].erase(id);
    Save();
    syncTrash(Json{{id,row}},Json::object());
    auto cleanCache=[](const std::string& name){
        auto file=fromUtf8(name);
        auto parent=normalized(file.parent_path());
        if (parent!=PROJECT_MODELS && parent!=PROJECT_MESHES && parent!=PROJECT_MATERIALS &&
            parent!=PROJECT_SHADERS && parent!=PROJECT_TEXTURES) return;
        if (!validId(utf8(file.stem())) || linked("Project") || linked(file.parent_path()) || linked(file)) return;
        for (auto& [id,res]:ResourceProperties::Instance()->resources)
            if (res && res->GetProjectFile()==name) return;
        if (fs::is_regular_file(file)) fs::remove(file);
    };
    cleanCache(metadata.value("Project Filepath",""));
    if (metadata.contains("Model Meshes"))
        for (auto& mesh:metadata.at("Model Meshes")) cleanCache(mesh.value("Project Path",""));
    Collect();
    Log("Permanently deleted",path);
}

const ProjectHistory::Json* ProjectHistory::Next(int chat,bool redo) const
{
    auto key=std::to_string(chat);
    if (!started || !state.at("stacks").contains(key)) return nullptr;
    auto& stack=state.at("stacks").at(key);
    if (redo) {
        for (auto& item:stack) if (!item.at("applied").get<bool>()) return &item;
    } else {
        for (auto it=stack.rbegin();it!=stack.rend();++it) if (it->at("applied").get<bool>()) return &*it;
    }
    return nullptr;
}

void ProjectHistory::Request(int chat,bool redo)
{
    Perform([&]{
        check(!app.scene->Playing() && !app.scene->Locked(),"Stop Play or pause Ember before using history.");
        auto group=Next(chat,redo);
        if (!group) return;
        for (auto& c:group->at("changes")) if (c.at("kind")=="scene" && c.at("path")!=scene) {
            auto path=c.at("path").get<std::string>();
            check(!path.starts_with("untitled-"),"The unsaved scene is no longer available.");
            auto id=group->at("id");
            Ask("Open affected scene","Open "+path+" to "+(redo?"redo ":"undo ")+group->value("label","")+"?",[=,this]{
                check(!Dirty(),"Save the current scene before switching.");
                check(Next(chat,redo) && Next(chat,redo)->at("id")==id,"History changed. Try again.");
                local(path);
                if (!app.scene->LoadScene(path)) throw std::runtime_error(app.scene->LastError());
                ResetScene();
                Replay(chat,redo);
            });
            return;
        }
        Replay(chat,redo);
    });
}

void ProjectHistory::Replay(int chat,bool redo)
{
    auto group=Next(chat,redo);
    check(group && !app.scene->Playing() && !app.scene->Locked(),"History is unavailable.");
    auto currentRows=Scripts::snapshot(app.scene->Authored());
    auto rows=currentRows;
    auto bins=state.at("pending");
    auto buffers=Drafts(), mats=Materials();
    auto oldBuffers=buffers, oldMats=mats;
    Values writes,rollback;
    std::set<std::string> paths, changedDrafts, changedMaterials;
    auto& list=group->at("changes");
    auto src=redo?"before":"after",dest=redo?"after":"before";
    std::map<std::string,Json> otherScenes;
    std::map<std::string,std::string> originals;
    for (size_t i=0;i<list.size();++i) {
        auto& c=list.at(redo?i:list.size()-1-i);
        auto path=c.at("path").get<std::string>();
        auto& a=c.at(src);
        auto& b=c.at(dest);
        auto conflict="Conflict at "+path+". A later edit would be lost. Resolve it first.";
        if (c.at("kind")=="scene") {
            if (path!=scene && !otherScenes.contains(path)) {
                check(path.starts_with("Project/Scenes/"),conflict);
                originals[path]=GameFiles::read(local(path));
                otherScenes[path]=Json::parse(originals[path]).at("GameObjects");
            }
            auto& data=path==scene?rows:otherScenes[path];
            auto it=std::ranges::find_if(data,[&](auto& row){return row.at("UUID")==c.at("uuid");});
            if (a.is_null()) {
                check(it==data.end(),conflict);
                auto pos=(std::min)(data.size(),c.at(std::string(dest)+"Index").get<size_t>());
                data.insert(data.begin()+pos,b);
            } else {
                check(it!=data.end(),conflict);
                if (b.is_null()) { check(*it==a,conflict); data.erase(it); }
                else {
                    auto updated=merge(*it,a,b,path+"/"+a.value("Name",""));
                    if (a.value("Parent_UUID","")!=b.value("Parent_UUID","")) {
                        data.erase(it);
                        data.insert(data.begin()+(std::min)(data.size(),c.at(std::string(dest)+"Index").get<size_t>()),updated);
                    } else *it=std::move(updated);
                }
            }
        } else if (c.at("kind")=="pending") {
            auto id=(a.is_null()?b:a).at("id").get<std::string>();
            check(a.is_null()?!bins.contains(id):bins.contains(id) && bins.at(id)==a,conflict);
            if (b.is_null()) bins.erase(id); else bins[id]=b;
        } else if (c.at("kind")=="draft") {
            check(get(buffers,path)==a,conflict);
            changedDrafts.insert(path);
            if (b.is_null()) buffers.erase(path); else buffers[path]=b;
        } else if (c.at("kind")=="material") {
            check(mats.contains(path),conflict);
            changedMaterials.insert(path);
            mats[path]=merge(mats.at(path),a,b,path);
        } else {
            check(c.at("kind")=="file","Unknown operation.");
            auto file=local(path);
            if (!writes.contains(path)) {
                check(get(disk,path)==a,conflict);
                if (a.is_null()) check(!fs::exists(file),conflict);
                else if (a=="folder") check(fs::is_directory(file),conflict);
                else check(fs::is_regular_file(file) && GameFiles::read(file)==GameFiles::read(blob(a)),conflict);
                rollback[path]=a;
            } else check(writes.at(path)==a,conflict);
            paths.insert(path);
            writes[path]=b;
        }
    }
    for (auto& path:paths) {
        check(!oldBuffers.contains(path) || changedDrafts.contains(path),"Unsaved changes in "+path);
        check(path!="BuildSettings.json" || !settings.dirty,"Finish editing project settings first.");
    }
    auto validate=[](Json& data) {
        // Keep children with their parent even after a reparent moved a whole subtree.
        std::map<std::string,std::vector<size_t>> children;
        for (size_t i=1;i<data.size();++i)
            children[data.at(i).value("Parent_UUID","")].push_back(i);
        Json ordered=Json::array();
        std::set<std::string> visited;
        auto visit=[&](auto& self,size_t index)->void {
            const auto& row=data.at(index);
            auto id=row.at("UUID").get<std::string>();
            check(visited.insert(id).second,"Invalid parent cycle.");
            ordered.push_back(row);
            for (auto child:children[id]) self(self,child);
        };
        visit(visit,0);
        check(data.size()==ordered.size(),"Conflict: a later edit depends on an object this operation removes.");
        SceneFormat::validate({{"GameObjects",ordered}},false);
        data=std::move(ordered);
    };
    validate(rows);
    for (auto& [path,data]:otherScenes) validate(data);
    auto applyMats=[&](const Values& values) {
        for (auto& path:changedMaterials) {
            if (!values.contains(path)) continue;
            auto& value=values.at(path);
            auto* res=ResourceProperties::Instance()->Find<ResourceMaterial>(value.at("UUID").get<std::string>().c_str());
            if (!res || !res->GetMaterial()) continue;
            nlohmann::JsonData data;
            data.data=value;
            res->GetMaterial()->Load(data);
        }
    };
    auto previous=disk;
    auto pendingBefore=state.at("pending");
    auto id=group->at("id");
    auto label=group->value("label","");
    if (chat && std::ranges::any_of(paths,[](auto& p){return p.ends_with(".cs");}))
        Authoring::project().deferPublication();
    try {
        for (auto& path:changedDrafts) if (oldBuffers.contains(path)) SetDraft(path,nullptr);
        Write(writes);
        Reload(paths);
        if (rows!=currentRows) ReplaceScene(scene,rows);
        for (auto& [path,data]:otherScenes) {
            GameFiles::replace(local(path),Json{{"GameObjects",data}}.dump(4));
            state["scenes"][path]={fs::last_write_time(local(path)).time_since_epoch().count(),fs::file_size(local(path))};
        }
        for (auto& path:changedDrafts) if (buffers.contains(path)) SetDraft(path,buffers.at(path));
        applyMats(mats);
        for (auto& [path,v]:writes) if (v.is_null()) disk.erase(path); else disk[path]=v;
        if (!paths.empty()) disk=Files();
        drafts=Drafts();
        materials=Materials();
        state["pending"]=bins;
        for (auto& item:state["stacks"][std::to_string(chat)]) if (item.at("id")==id) item["applied"]=redo;
        StoreRecovery();
        Save();
    } catch (...) {
        disk=previous;
        state["pending"]=pendingBefore;
        for (auto& item:state["stacks"][std::to_string(chat)]) if (item.at("id")==id) item["applied"]=!redo;
        Write(rollback);
        Reload(paths);
        if (rows!=currentRows) ReplaceScene(scene,currentRows);
        for (auto& [path,text]:originals) GameFiles::replace(local(path),text);
        for (auto& path:changedDrafts) SetDraft(path,get(oldBuffers,path));
        applyMats(oldMats);
        throw;
    }
    syncTrash(pendingBefore,bins);
    Log(std::string(redo?"Redo ":"Undo ")+(chat?"Ember task":"operation"),label);
}

void ProjectHistory::Ask(std::string title,std::string body,std::function<void()> yes)
{
    check(confirm.empty(),"Finish the current review first.");
    confirm=std::move(title);
    message=std::move(body);
    pending=std::move(yes);
}

void ProjectHistory::RememberCursor()
{
    for (auto& stack:state.at("stacks")) for (auto& group:stack)
        for (auto& change:group.at("changes"))
            if (change.at("kind")=="scene" && change.at("path")==scene)
                change["saved"]=group.at("applied");
}

void ProjectHistory::RevertCursor(const std::string& path)
{
    for (auto& stack:state.at("stacks")) {
        for (auto& group:stack) {
            auto& changes=group.at("changes").get_ref<Json::array_t&>();
            bool onlyScene=std::ranges::all_of(changes,[&](const Json& c){
                return c.at("path")==path && c.at("kind")=="scene";
            });
            std::erase_if(changes,[&](const Json& change) {
                if (change.at("kind")!="scene" || change.at("path")!=path) return false;
                if (!change.contains("saved")) return true;
                if (change.at("saved")!=group.at("applied")) {
                    if (onlyScene) group["applied"]=change.at("saved");
                    else return true;
                }
                return false;
            });
        }
        std::erase_if(stack.get_ref<Json::array_t&>(),[](auto& group){return group.at("changes").empty();});
    }
}

void ProjectHistory::Discard()
{
    if (Dirty()) {
        RevertCursor(scene);
        ReplaceScene(scene,saved);
        Save();
    }
    StoreRecovery();
}

void ProjectHistory::SaveCurrent()
{
    if (app.scene->editingPrefab) { Fail("Save the prefab from the top toolbar."); return; }
    if (app.scene->CurrentPath().empty()) settings.choose("Save Scene As");
    else if (!app.scene->SaveScene(scene)) Fail(app.scene->LastError());
}

void ProjectHistory::Switch(std::string path)
{
    if (app.scene->Playing() || app.scene->Locked()) return;
    Perform([this]{Capture(true);});
    if (!error.empty()) return;
    target=std::move(path);
    switching=true;
    if (!Dirty()) Perform([this]{ResumeSwitch();});
}

void ProjectHistory::ResumeSwitch()
{
    switching=false;
    if (quitting) {
        quitting=false;
        app.StopEngine();
        return;
    }
    if (target.empty()) app.scene->NewScene();
    else if (!app.scene->LoadScene(target)) throw std::runtime_error(app.scene->LastError());
    ResetScene();
    Log(target.empty()?"New scene":"Open scene",scene);
    StoreRecovery();
}

bool ProjectHistory::Quit()
{
    if (app.scene->editingPrefab) { Fail("Return from prefab editing with Back in the top toolbar before quitting."); return false; }
    if (started && !app.scene->Playing()) Perform([&]{ Capture(true); });
    if (Dirty() && app.scene->Playing()) { Fail("Stop Play before closing a modified scene."); return false; }
    if (Dirty()) { quitting=switching=true; return false; }
    if (!code.RequestExit()) return false;
    closing=true;
    if (started && recovery.is_null()) {
        std::error_code ec;
        fs::remove(recoveryFile,ec);
    }
    return true;
}

void ProjectHistory::Recover()
{
    auto path=recovery.at("path").get<std::string>();
    if (recovery.contains("objects")) {
        bool untitled=path.starts_with("untitled-");
        if (!untitled && (!fs::exists(local(path)) || GameFiles::read(local(path))!=recovery.at("base").get<std::string>())) {
            path="untitled-"+LS_UUID::Generate();
            untitled=true;
        }
        if (!untitled) {
            if (!app.scene->LoadScene(path)) throw std::runtime_error(app.scene->LastError());
            ResetScene();
        } else {
            app.scene->NewScene();
            ResetScene();
        }
        ReplaceScene(path,recovery.at("objects"));
    }
    for (auto& [file,v]:recovery.at("drafts").items()) SetDraft(file,v);
    recovery=nullptr;
    drafts=Drafts();
    StoreRecovery();
    Log("Recovered unsaved work",path);
}

void ProjectHistory::Configure(bool ember)
{
    auto& count=ember?taskDepth:depth;
    int limit=ember?100:1000;
    ImGui::SetNextItemWidth(150);
    if (ImGui::InputInt(ember?"##taskDepth":"##undoDepth",&count,1,10))
        count=std::clamp(count,1,limit);
    ImGui::SetItemTooltip("1 to %d %s. Activity and pending deletions are kept.",limit,ember?"tasks per chat":"operations");
    if (ImGui::IsItemDeactivatedAfterEdit() && started) Perform([&]{Trim(); Save(); Collect();});
}

void ProjectHistory::Menu()
{
    auto* ctx=ImGui::GetCurrentContext();
    auto* nav=ctx->NavWindow?ctx->NavWindow->RootWindow:nullptr;
    bool available=started && !app.scene->Playing() && !app.scene->Locked() && confirm.empty() &&
        !switching && recovery.is_null();
    bool keyboard=available && !ctx->IO.WantTextInput && !ctx->ActiveId &&
        (!nav || nav!=ImGui::FindWindowByName("Code Editor")) &&
        !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
    if (keyboard) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_Z)) Request(0,false);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl|ImGuiKey_Y)) Request(0,true);
    }
    if (!ImGui::BeginMenu("Edit")) return;
    for (bool redo:{false,true}) {
        auto group=Next(0,redo);
        std::string label=redo?"Redo":"Undo";
        if (group) label+=" "+group->value("label","");
        if (ImGui::MenuItem(label.c_str(),redo?"Ctrl+Y":"Ctrl+Z",false,available && group)) Request(0,redo);
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Refresh Assets",nullptr,false,available)) Perform([&]{Refresh();});
    ImGui::EndMenu();
}

void ProjectHistory::ChatButtons(const Ember::Conversation& chat)
{
    for (bool redo:{false,true}) {
        if (redo) ImGui::SameLine();
        auto group=Next(chat.id,redo);
        ImGui::BeginDisabled(!group || chat.busy() || chat.task || app.scene->Playing() || app.scene->Locked());
        if (ImGui::Button(redo?"Redo":"Undo")) Request(chat.id,redo);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s Task: %s",redo?"Redo":"Undo",group?group->value("label","").c_str():"None");
    }
}

void ProjectHistory::Update()
{
    if (BeginWindow() && started && ImGui::BeginTabBar("##history")) {
        if (ImGui::BeginTabItem("Activity")) {
            static std::string filter;
            ImGui::SetNextItemWidth(-1);
            ImGui::InputTextWithHint("##search","Search actor, action, task or path",&filter);
            if (ImGui::BeginChild("##activity")) {
                for (auto it=activity.rbegin();it!=activity.rend();++it) {
                    auto& row=*it;
                    if (!filter.empty() && !ImStristr(row.dump().c_str(),nullptr,filter.c_str(),nullptr)) continue;
                    ImGui::PushID(int(it-activity.rbegin()));
                    auto summary=row.value("time","")+"    "+row.value("actor","")+"    "+row.value("action","");
                    bool open=ImGui::TreeNodeEx("##event",ImGuiTreeNodeFlags_SpanAvailWidth,"%s",summary.c_str());
                    ImGui::TextWrapped("%s",row.value("target","").c_str());
                    if (open) {
                        if (row.contains("details")) for (auto& [k,v]:row.at("details").items())
                            ImGui::TextWrapped("%s   %s",k.c_str(),v.get<std::string>().c_str());
                        else ImGui::TextDisabled("Recorded locally");
                        ImGui::TreePop();
                    }
                    ImGui::Separator();
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Undo / Redo")) {
            ImGui::BeginDisabled(app.scene->Playing() || app.scene->Locked());
            for (bool redo:{false,true}) {
                if (redo) ImGui::SameLine();
                ImGui::BeginDisabled(!Next(0,redo));
                if (ImGui::Button(redo?"Redo":"Undo")) Request(0,redo);
                ImGui::EndDisabled();
            }
            ImGui::EndDisabled();
            ImGui::SeparatorText("Manual operations");
            if (state["stacks"].contains("0")) {
                auto& stack=state.at("stacks").at("0");
                for (auto it=stack.rbegin();it!=stack.rend();++it) {
                    auto label=it->value("label","");
                    if (&*it==Next(0,false)) ImGui::SeparatorText("Current position");
                    if (it->at("applied")==true) ImGui::TextUnformatted(label.c_str());
                    else ImGui::TextDisabled("%s",label.c_str());
                }
            }
            if (!Next(0,false)) ImGui::SeparatorText("Current position");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Pending Deletions")) {
            ImGui::TextWrapped("Keep items here until you restore or permanently delete them.");
            ImGui::BeginDisabled(app.scene->Playing() || app.scene->Locked());
            for (auto& [key,row]:state.at("pending").items()) {
                auto id=std::string(key), path=row.value("path","");
                ImGui::PushID(id.c_str());
                ImGui::Separator();
                ImGui::TextWrapped("%s",path.c_str());
                ImGui::TextDisabled("%s    %s",row.value("actor","").c_str(),row.value("time","").c_str());
                if (ImGui::Button("Restore")) Ask("Restore asset","Restore "+path+" with its original identity?",[this,id]{Restore(id);});
                ImGui::SameLine();
                if (ImGui::Button("Delete permanently"))
                    Ask("Delete permanently","Permanently remove "+path+"? Related manual and Ember undo operations will be removed. This cannot be undone.",[this,id]{Purge(id);});
                ImGui::PopID();
            }
            ImGui::EndDisabled();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

void ProjectHistory::Dialogs()
{
    if (needsSave && settings.dialog.empty()) {
        needsSave=false;
        if (!Dirty()) Perform([this]{ResumeSwitch();});
    }
    auto title=!error.empty()?"History conflict":!recovery.is_null()?"Recover unsaved work":
        switching && !needsSave?"Unsaved scene":confirm.c_str();
    if (!*title) return;
    ImGui::OpenPopup(title);
    ImGui::SetNextWindowSizeConstraints({320,0},{ImGui::GetFontSize()*38,ImGui::GetMainViewport()->Size.y*.8f});
    if (!ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
    auto button=[](const char* label){
        if (!ImGui::Button(label)) return false;
        ImGui::CloseCurrentPopup();
        return true;
    };
    if (!error.empty()) {
        ImGui::TextWrapped("%s",error.c_str());
        if (button("OK")) error.clear();
    } else if (!recovery.is_null()) {
        ImGui::TextWrapped("A previous session ended with unsaved edits. Recover the drafts without overwriting saved files?");
        if (button("Recover")) Perform([this]{Recover();});
        ImGui::SameLine();
        if (button("Discard")) Perform([this]{
            if (recovery.contains("objects")) RevertCursor(recovery.value("path",""));
            recovery=nullptr; fs::remove(recoveryFile); Save(); Collect();
        });
    } else if (switching && !needsSave) {
        ImGui::TextWrapped("Save changes to %s?",scene.c_str());
        if (button("Save")) Perform([this]{
            if (app.scene->CurrentPath().empty()) { needsSave=true; settings.choose("Save Scene As"); }
            else if (app.scene->SaveScene(scene)) ResumeSwitch();
            else Fail(app.scene->LastError());
        });
        ImGui::SameLine();
        if (button("Discard")) Perform([this]{Discard(); ResumeSwitch();});
        ImGui::SameLine();
        if (button("Cancel")) switching=quitting=false;
    } else {
        ImGui::TextWrapped("%s",message.c_str());
        if (button("Cancel")) { pending={}; confirm.clear(); }
        ImGui::SameLine();
        if (button(confirm=="Delete asset"?"Delete":confirm=="Delete permanently"?"Delete permanently":"Continue") && pending) {
            confirm.clear();
            Perform(std::exchange(pending,{}));
        }
    }
    ImGui::EndPopup();
}
