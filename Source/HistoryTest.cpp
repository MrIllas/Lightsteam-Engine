#include "Application.h"
#include "ModuleScene.h"
#include "GameObject.h"
#include "ComponentScript.h"
#include "ComponentMaterial.h"
#include "Material.h"
#include "ShaderManager.h"
#include "Graphics.h"
#include "ResourceMaterial.h"
#include "ModuleResources.h"
#include "Authoring.h"
#include "EmberChat.h"
#include "ProjectHistory.h"

void HistoryTest(Application& app)
{
    namespace fs=std::filesystem;
    auto& h=*ProjectHistory::current;
    auto check=[&](bool ok,const std::string& reason) {
        if (!ok || !h.error.empty()) throw std::runtime_error(reason+" "+h.error);
    };
    check(h.started,"History did not initialize");
    auto* player=new GameObject("Player");
    app.scene->Authored()->AddChildren(player);
    auto id=player->uuid;
    auto find=[&]{return Scripts::find(app.scene->Authored(),id);};
    h.Capture(true);
    h.Request(0,false);
    check(!find(),"Manual undo");
    h.Request(0,true);
    check(find() && find()->name=="Player","Manual redo");
    Ember::Conversation chat;
    chat.id=77;
    chat.title="Test";
    chat.turns.emplace_back();
    Ember::Step step{"rename_object"};
    h.Task(chat,step,true);
    find()->name="Hero";
    h.Task(chat,step,false);
    h.Task(chat,step,true);
    find()->name="Actor";
    h.Task(chat,step,false);
    check(h.state.at("stacks").at("77").size()==1,"Task split");
    find()->active=false;
    h.Capture(true);
    h.Request(77,false);
    check(find()->name=="Player" && !find()->active,"Interleaved edit lost");
    h.Request(0,false);
    check(find()->name=="Player" && find()->active,"Manual history crossed into Ember");
    h.Request(77,true);
    check(find()->name=="Actor","Task redo");
    find()->name="Conflict";
    h.Capture(true);
    h.Request(77,false);
    if (h.error.empty() || find()->name!="Conflict") throw std::runtime_error("Conflict lost user work");
    h.error.clear();
    h.Request(0,false);
    h.Request(77,false);
    check(find()->name=="Player","Conflict resolution");
    h.Forget(77);
    check(!h.Next(77,true) && !h.activity.empty(),"Chat removal");
    puts("PASS manual and Ember isolation, task grouping, conflicts and chat deletion");

    auto& project=Authoring::project();
    const std::string file="Assets/HistoryFixture.cs";
    auto create=project.create(file);
    check(create.ok,create.message());
    auto uuid=project.buffers().at(file).id;
    auto* scripts=static_cast<ComponentScript*>(find()->CreateComponent(SCRIPT));
    scripts->entries.push_back({"fixture",uuid,"HistoryFixture",false,{{"speed",{{"value",3}}}}});
    h.Capture(true);
    check(app.scene->SaveScene("Project/Scenes/History.sc"),"Scene save");
    check(h.Review(file).contains("Player / Script"),"Reference scan");
    auto before=Scripts::snapshot(app.scene->Authored());
    h.Delete(file);
    check(!fs::exists(file) && !fs::exists(file+".meta") && h.state.at("pending").size()==1,"Staging");
    check(before==Scripts::snapshot(app.scene->Authored()),"Removed serialized data");
    h.Request(0,false);
    check(fs::exists(file) && project.buffers().at(file).id==uuid && h.state.at("pending").empty(),"Restore identity");
    h.Request(0,true);
    check(!fs::exists(file),"Redo deletion");
    auto trash=h.state.at("pending").begin().key();
    h.Restore(trash);
    check(project.buffers().at(file).id==uuid,"Explicit restore");
    h.Request(0,false);
    check(!fs::exists(file),"Undo restore");
    h.Purge(trash);
    check(h.state.at("pending").empty() && !fs::exists(fs::path(".lightsteam/Trash")/trash),"Purge");
    puts("PASS pending deletions, script IDs, serialized overrides, restore and purge");

    const std::string surface="Assets/TestSurface.material";
    GameFiles::write(surface,"");
    h.Refresh();
    auto materialId=ProjectHistory::Json::parse(GameFiles::read(surface+".meta")).at("UUID").get<std::string>();
    auto* material=ResourceProperties::Instance()->Find<ResourceMaterial>(materialId.c_str());
    check(material!=nullptr,"Missing material resource");
    material->ImportFromProject(static_cast<ComponentMaterial*>(find()->CreateComponent(MATERIAL)));
    h.Capture(true);
    h.Delete(surface);
    auto slot=[&]{return find()->GetComponent<ComponentMaterial>(MATERIAL);};
    check(!slot()->material && slot()->missingMaterial==materialId,"Missing material identity");
    h.Request(0,false);
    check(slot()->material && slot()->material->uuid==materialId,"Material restoration");
    puts("PASS live material reference preservation and restoration");
    nlohmann::JsonData missing;
    missing.SetString("Name",slot()->material->name);
    missing.SetString("UUID",materialId);
    missing.SetString("Shader Uuid","missing-history-shader");
    missing.data["Uniforms"]={{{"Name","exposure"},{"Type",Graphics::Float},{"Value",0.5}}};
    slot()->material->Load(missing);
    h.Capture(true);
    slot()->material->SetShader(ShaderManager::BaseShader());
    h.Capture(true);
    h.Request(0,false);
    check(slot()->material->missingShader=="missing-history-shader" &&
        missing.data["Uniforms"]==slot()->material->SerializedUniforms(),"Undo lost unresolved shader values");
    h.Request(0,true);
    check(slot()->material->missingShader.empty() && slot()->material->GetShader()==ShaderManager::BaseShader(),
        "Redo retained missing shader");
    puts("PASS missing shader clear, undo and redo");

    const std::string generated="Assets/Task.cs";
    chat.turns.emplace_back();
    auto task=[&](const std::string& action,auto mutation) {
        Ember::Step op{action,{{"path",generated}}};
        h.Task(chat,op,true);
        mutation();
        h.Task(chat,op,false);
    };
    task("create_script",[&]{check(project.create(generated).ok,"Task creation");});
    task("edit_code",[&]{check(project.edit(generated,project.buffers().at(generated).revision,"// task").ok,"Task edit");});
    task("save_code",[&]{check(project.save(generated,project.buffers().at(generated).revision,false).ok,"Task save");});
    h.Request(77,false);
    check(!fs::exists(generated) && !project.buffers().contains(generated),"Task undo left a document");
    h.Request(77,true);
    check(GameFiles::read(generated)=="// task" && !project.buffers().at(generated).dirty(),"Task replay");
    chat.turns.emplace_back();
    puts("PASS combined script creation, buffer edit and save in one task");

    const std::string doc="Assets/History.txt";
    GameFiles::write(doc,"initial");
    h.Refresh();
    auto side=GameFiles::read(doc+".meta");
    h.Task(chat,{"delete_asset",{{"path",doc},{"reason","Remove temporary test data"}}},true);
    h.Delete(doc);
    h.Task(chat,step,false);
    check(h.activity.back().at("actor")=="Ember" && !fs::exists(doc),"Ember deletion attribution");
    h.Request(77,false);
    check(GameFiles::read(doc)=="initial" && GameFiles::read(doc+".meta")==side,"Ember undo deletion");
    h.Request(77,true);
    check(!fs::exists(doc),"Ember redo deletion");
    h.Forget(77);
    auto pending=h.state.at("pending").begin().key();
    h.state["pending"].erase(pending);
    h.Save();
    if (h.watch && h.watch!=INVALID_HANDLE_VALUE) FindCloseChangeNotification(h.watch);
    h.watch=nullptr;
    h.activity.clear(); h.disk.clear(); h.state=nullptr; h.started=false;
    h.Load();
    check(h.state.at("pending").contains(pending),"Interrupted deletion missing from review");
    if (!h.recovery.is_null()) h.Recover();
    check(fs::exists(fs::path(".lightsteam/Trash")/pending/"files"/"History.txt"),"Lost pending file on chat deletion");
    h.Restore(pending);
    check(fs::is_empty(".lightsteam/Trash"),"Stale staged copy");
    GameFiles::replace(doc,"edited");
    h.Capture(true);
    h.Request(0,false);
    check(GameFiles::read(doc)=="initial","File undo");
    h.Request(0,true);
    check(GameFiles::read(doc)=="edited","File redo");
    auto renamed="Assets/Renamed.txt";
    fs::rename(doc,renamed);
    fs::rename(doc+".meta","Assets/Renamed.txt.meta");
    h.Capture(true);
    h.Request(0,false);
    check(fs::exists(doc) && !fs::exists(renamed),"Rename undo");
    puts("PASS Ember deletion attribution, chat deletion, text save and rename");

    auto child=new GameObject("Child");
    find()->AddChildren(child);
    auto childId=child->uuid;
    child->AddChildren(new GameObject("Grandchild"));
    h.Capture(true);
    h.Request(0,false);
    check(!Scripts::find(app.scene->Authored(),childId),"Subtree undo");
    h.Request(0,true);
    check(Scripts::find(app.scene->Authored(),childId)->children.size()==1,"Subtree redo");
    auto original=h.scene;
    check(app.scene->SaveScene(original),"Save original scene");
    h.Switch("Project/Scenes/Main.sc");
    h.Request(0,false);
    check(bool(h.pending),"Cross-scene review missing");
    h.confirm.clear();
    std::exchange(h.pending,{})();
    check(h.scene==original && !Scripts::find(app.scene->Authored(),childId),"Cross-scene undo");
    puts("PASS subtree and cross-scene undo");

    GameFiles::write("Assets/External.txt","first");
    h.Capture(true);
    GameFiles::write("Assets/External.txt","second");
    h.Refresh();
    check(GameFiles::read("Assets/External.txt")=="second" && h.activity.back().at("actor")=="External","External change");
    find()->name="Saved";
    h.Capture(true);
    check(app.scene->SaveScene(h.scene),"Save for restart");
    h.Request(0,false);
    check(find()->name=="Player","Undo after saving");
    check(app.scene->SaveScene(h.scene),"Save after undo");
    find()->name="Discard this";
    h.Capture(true);
    h.Discard();
    check(find()->name=="Player" && !h.Dirty(),"Discard");
    find()->name="Saved";
    h.Capture(true);
    h.Request(0,false);
    GameFiles::write("Project/Scenes/Offline.sc",GameFiles::read(h.scene));
    h.Refresh();
    check(h.activity.back().at("actor")=="External" && h.activity.back().at("target")=="Project/Scenes/Offline.sc",
        "Unopened scene event");
    auto count=h.activity.size();
    if (h.watch && h.watch!=INVALID_HANDLE_VALUE) FindCloseChangeNotification(h.watch);
    h.watch=nullptr;
    h.activity.clear(); h.disk.clear(); h.state=nullptr; h.started=false;
    h.Load();
    check(h.activity.size()>=count && h.Next(0,true),"Restart cursor");
    h.Request(0,true);
    check(find()->name=="Saved","Redo after restart");
    check(fs::exists(".lightsteam/Undo/recovery.json"),"Missing recovery");
    h.recovery=ProjectHistory::Json::parse(GameFiles::read(".lightsteam/Undo/recovery.json"));
    h.Recover();
    check(find()->name=="Saved","Recovery lost edits");
    h.depth=1;
    h.Trim();
    check(h.state.at("stacks").at("0").size()==1,"Limit");
    h.enabled=true;
    ImGui::SetWindowFocus("Scene");
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl,true);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Z,true);
    puts("PASS external refresh, history persistence, cursor, depth and crash recovery");
}

void HistoryKeyboardTest(Application& app,int frame)
{
    auto& io=ImGui::GetIO();
    auto rows=Scripts::snapshot(app.scene->Authored());
    auto has=[&](const std::string& name){
        return std::ranges::any_of(rows,[&](auto& row){return row.value("Name","")==name;});
    };
    if (frame==5) {
        io.AddKeyEvent(ImGuiKey_Z,false);
        io.AddKeyEvent(ImGuiMod_Ctrl,false);
        if (!has("Player")) throw std::runtime_error("Ctrl+Z did not undo");
    }
    if (frame==7) {
        io.AddKeyEvent(ImGuiMod_Ctrl,true);
        io.AddKeyEvent(ImGuiKey_Y,true);
    }
    if (frame==9) {
        io.AddKeyEvent(ImGuiKey_Y,false);
        io.AddKeyEvent(ImGuiMod_Ctrl,false);
        if (!has("Saved")) throw std::runtime_error("Ctrl+Y did not redo");
        puts("PASS keyboard Ctrl+Z and Ctrl+Y");
    }
}
