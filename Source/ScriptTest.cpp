#include "Application.h"
#include "WindowCodeEditor.h"
#include "ModuleEditor.h"
#include "Loggs.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include "Authoring.h"
#include "GameBuilder.h"
#include "ModuleScene.h"
#include "GameObject.h"
#include "GameTime.h"
#include "ComponentScript.h"
#include "ComponentTransform.h"
#include "ComponentMaterial.h"
#include "ModuleResources.h"
#include "ModuleCamera3D.h"
#include "ResourceMaterial.h"
#include "ResourceShader.h"
#include "Material.h"
#include "ShaderUniform.h"
#include "imgui_internal.h"
#include <stdexcept>

using namespace Authoring;
namespace {
void require(bool ok,std::string reason) { if (!ok) throw std::runtime_error(reason); }
Json expect(Result r) { if (!r.ok) throw std::runtime_error(r.data.dump()); return r.data; }
}
void ScriptTest(Application& app, int frame)
{
    if (frame!=3) return;
    require(std::filesystem::exists("ScriptingTest.fixture"),"Run Validate-Scripting.ps1 in a disposable project");
    auto& p=project();
    auto& scene=*app.scene;
    auto camera=new GameObject("Probe");
    scene.Authored()->AddChildren(camera);
    camera->CreateComponent(CAMERA);
    auto resources=ResourceProperties::Instance();
    auto shader=resources->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER).at(0);
    auto material=resources->GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL).at(0);
    auto before=p.inspect(scene);
    auto id=before.at("objects").back().at("UUID").get<std::string>();
    expect(p.control(scene,Control::Play));
    expect(p.control(scene,Control::Pause));
    expect(p.control(scene,Control::Tick));
    expect(p.control(scene,Control::Stop));
    require(before==p.inspect(scene),"Script-free Play regression");
    auto api=p.api();
    require(api.at("types").at("Lightsteam.Transform").at("members").dump().find("Translate(Lightsteam.Vector3)")!=std::string::npos,"Missing Translate signature");
    std::string forward;
    for (auto& [name,key]:api.at("types").at("Lightsteam.Key").at("values").items()) if (key==SDL_SCANCODE_W) forward=name;
    require(forward=="W","Input mismatch");
    std::string path="Assets/Tests/Motion.cs";
    expect(p.create(path));
    p.setAutoCompile(false);
    auto revision=p.buffers().at(path).revision;
    std::string code=R"(using Lightsteam;
public class Motion : Behaviour {
    [Header("Movement"), Range(0,20), Tooltip("Units per update")] public float speed=1;
    public Resource[] shaders;
    public override void Awake() {
        if (shaders[0]==null) throw new System.Exception("Missing script dependency");
        var material=gameObject.GetComponent<Material>();
        if (material!=null) material.SetFloat("strength",0.75f);
    }
    public override void Update() {
        transform.Translate(Vector3.Right * speed);
        _ = Input.GetKey(Key.INPUT_KEY);
        if (Scene.Current=="Test") Scene.Load("Second");
    }
})";
    code.replace(code.find("INPUT_KEY"),9,forward);
    expect(p.edit(path,revision,code));
    auto conflict=p.edit(path,revision,"bad");
    require(!conflict.ok && conflict.data.at("code")=="LS409","Stale edit accepted");
    expect(p.edit(path,p.buffers().at(path).revision,code+"\n"));
    auto pos=code.find("transform.Translate");
    auto line=std::count(code.begin(),code.begin()+pos,'\n');
    auto suggestions=expect(p.language(Language::Complete,path,line,18));
    require(suggestions.dump().find("Translate")!=std::string::npos,"Missing completion "+suggestions.dump());
    auto definition=expect(p.language(Language::Definition,path,line,46));
    require(!definition.empty(),"Missing definition");
    auto references=expect(p.language(Language::References,path,line,46));
    require(!references.empty(),"Missing references");
    auto signature=expect(p.language(Language::Signature,path,line,44));
    require(signature.dump().find("Translate")!=std::string::npos,"Missing signature "+signature.dump());
    expect(p.language(Language::Rename,path,line,46,"velocity"));
    require(p.buffers().at(path).text.find("Right * velocity")!=std::string::npos,"Symbol rename failed");
    expect(p.language(Language::Format,path,0,0));
    expect(p.edit(path,p.buffers().at(path).revision,code));
    puts("PASS Roslyn completion, navigation, signature, rename and format in unsaved source");
    expect(p.saveAll());
    expect(p.compile(false));
    auto key=expect(p.attach(scene,id,"Motion")).at("instanceId").get<std::string>();
    auto invalid=p.setField(scene,key,"speed",25);
    require(!invalid.ok && invalid.data.at("expected").at("max")==20,"Bad range accepted");
    expect(p.setField(scene,key,"speed",3));
    expect(p.setField(scene,key,"shaders",Json::array({shader->GetUUID()})));
    expect(p.sceneFile(scene,"Project/Scenes/Second.sc",true));
    require(scene.SaveScene("Project/Scenes/Test.sc"),scene.LastError());
    GameBuilder::Settings settings;
    settings.game.product="ScriptGame";
    settings.game.scenes={"Project/Scenes/Test.sc","Project/Scenes/Second.sc"};
    GameBuilder::saveSettings(settings);
    auto original=p.inspect(scene);
    expect(p.control(scene,Control::Play));
    expect(p.control(scene,Control::Pause));
    expect(p.control(scene,Control::Tick));
    require(p.inspect(scene).at("live").at(key).at("values").at("speed")==3,"Live field query failed");
    auto moved=p.inspect(scene).at("objects").back().at("Components")[0].at("Position")[0];
    require(moved==3,"Expected native X=3, messages "+Scripts::messages.dump());
    expect(p.control(scene,Control::Stop));
    require(original==p.inspect(scene),"Authored data changed");
    require(Scripts::messages.empty(),"Unexpected messages "+Scripts::messages.dump());
    puts("PASS editor Play native X=3, Stop restored X=0");
    auto saveCode=[&](std::string text) {
        expect(p.edit(path,p.buffers().at(path).revision,text));
        expect(p.saveAll());
    };
    auto good=p.assembly();
    for (auto bad:{"public class Bad {","public class Bad { int x = \"bad\"; }"}) {
        saveCode(bad);
        require(!p.compile(false).ok && good==p.assembly(),"Bad assembly published");
        auto diag=p.status().at("diagnostics")[0];
        require(diag.at("path")==path && diag.at("column")>0 && diag.at("severity")=="Error","Missing error span");
        require(!p.control(scene,Control::Play).ok && !scene.Playing(),"Stale Play");
        require(!p.build(settings).ok,"Stale export");
        printf("PASS blocked Play and export %s\n",diag.dump().c_str());
    }
    saveCode(code);
    expect(p.compile(true));
    expect(p.edit(path,p.buffers().at(path).revision,code+"// new revision"));
    while (p.busy()) { p.poll(); SDL_Delay(1); }
    require(!p.status().at("current").get<bool>() && p.assembly()==good,"Stale task published");
    GameFiles::replace(path,code+"// disk revision");
    expect(p.refresh());
    require(!p.save(path,p.buffers().at(path).revision).ok && p.buffers().at(path).text.ends_with("new revision"),"External edit overwritten");
    expect(p.reload(path,p.buffers().at(path).revision));
    saveCode(code);
    expect(p.compile(false));
    puts("PASS superseded compile, external edit conflict and recovery");
    auto x=[&](){ return Scripts::find(SceneProperties::Instance()->root,id)->GetComponent<ComponentTransform>(TRANSFORM)->position.x; };
    expect(p.control(scene,Control::Play));
    expect(p.control(scene,Control::Pause));
    auto changed=code;
    changed.replace(changed.find("Right * speed"),13,"Right * speed * 2");
    saveCode(changed);
    expect(p.compile(false));
    expect(p.control(scene,Control::Tick));
    require(x()==3 && GameTime::IsPaused(),"Paused hot reload");
    expect(p.control(scene,Control::Resume));
    scene.Step(1.f/60);
    require(x()==6,"Resume switched code");
    expect(p.control(scene,Control::Stop));
    expect(p.control(scene,Control::Play));
    scene.Step(1.f/60);
    require(x()==6,"New assembly not loaded");
    expect(p.control(scene,Control::Stop));
    require(Scripts::messages.empty(),"Lingering handles");
    puts("PASS no hot reload, next Play uses new code");

    std::string extra="Assets/Tests/Support.cs";
    expect(p.create(extra));
    auto asset=p.buffers().at(extra).id;
    expect(p.relocate(extra,p.buffers().at(extra).revision,"Assets/Support.cs"));
    extra="Assets/Support.cs";
    require(p.buffers().at(extra).id==asset,"Move lost script UUID");
    std::string support=R"(using Lightsteam;
using System.Collections.Generic;
namespace Tests;
public enum Mode { Walk, Run }
public class Record : Behaviour {
    [SerializeField] private Camera lens;
    [HideInInspector] public bool hidden;
    public List<Mode> modes = new();
    public GameObject[] objects;
    public Record peer;
    public bool child;
    public static int counter;
    public override void Awake() {
        if (!child && (lens==null || !hidden || modes[0]!=Mode.Run || peer==null || objects[0].Id!=gameObject.Id))
            throw new System.Exception("Binding before Awake failed");
        Debug.Log("Awake"+(++counter));
    }
    public override void OnEnable() => Debug.Log("Enable");
    public override void Start() => Debug.Log("Start");
    public override void FixedUpdate() => Debug.Log("Fixed");
    public override void Update() {
        Debug.Log("Update");
        if (!child) peer.enabled=!peer.enabled;
    }
    public override void LateUpdate() => Debug.Log("Late");
    public override void OnDisable() => Debug.Log("Disable");
    public override void OnDestroy() => Debug.Log("Destroy");
    public override void OnApplicationQuit() => Debug.Log("Quit");
}
public class Fault : Behaviour {
    public override void Update() => throw new System.Exception("deliberate");
}
public class Reaper : Behaviour {
    public override void Update() => gameObject.Destroy();
    public override void OnDisable() => Debug.Log("reaper-disabled");
    public override void OnDestroy() => Debug.Log("reaper-destroyed");
    public override void OnApplicationQuit() => Debug.Log("reaper-quit");
}
public class BadConstructor : Behaviour {
    public BadConstructor() {
        if (System.IO.File.Exists("fail.fixture")) throw new System.Exception("Startup probe");
    }
}
public class Stale : Behaviour {
    GameObject temp;
    public override void Start() { temp=GameObject.Create(); temp.Destroy(); }
    public override void Update() => temp.Name="test";
})";
    expect(p.edit(extra,p.buffers().at(extra).revision,support));
    expect(p.saveAll());
    saveCode(code);
    expect(p.compile(false));
    auto& fields=p.types().at("Tests.Record").at("fields");
    require(fields.at("lens").at("private") && fields.at("hidden").at("hidden"),"SerializeField and HideInInspector");
    auto& speed=p.types().at("Motion").at("fields").at("speed");
    require(speed.at("header")=="Movement" && speed.at("tooltip")=="Units per update" && speed.at("range"),"Inspector attributes");
    auto badCtor=expect(p.attach(scene,id,"Tests.BadConstructor")).value("instanceId","");
    auto safe=p.inspect(scene);
    auto active=CameraProperties::Instance()->gameCameras.at(0);
    GameFiles::write("fail.fixture","test");
    auto failed=p.control(scene,Control::Play);
    std::filesystem::remove("fail.fixture");
    require(!failed.ok && failed.message().find("Startup probe")!=std::string::npos && p.inspect(scene)==safe &&
        CameraProperties::Instance()->gameCameras.at(0)==active && GameTime::IsStopped(),"Partial startup leaked");
    expect(p.change(scene,badCtor,Change::Remove));
    puts("PASS failed startup rollback and camera restoration");
    expect(p.change(scene,key,Change::Disable));
    auto a=expect(p.attach(scene,id,"Tests.Record")).value("instanceId","");
    auto b=expect(p.attach(scene,id,"Tests.Record")).value("instanceId","");
    expect(p.setField(scene,a,"lens",id));
    expect(p.setField(scene,a,"hidden",true));
    expect(p.setField(scene,a,"modes",Json::array({"Run","Walk"})));
    expect(p.setField(scene,a,"objects",Json::array({id})));
    expect(p.setField(scene,a,"peer",b));
    expect(p.setField(scene,b,"child",true));
    expect(p.attach(scene,id,"Tests.Fault"));
    expect(p.attach(scene,id,"Tests.Stale"));
    require(scene.SaveScene("Project/Scenes/Checks.sc"),scene.LastError());
    auto saved=p.inspect(scene);
    expect(p.edit(extra,p.buffers().at(extra).revision,"namespace Tests;"));
    expect(p.saveAll()); expect(p.compile(false));
    require(scene.LoadScene("Project/Scenes/Checks.sc") && !p.validate(saved.at("objects")).ok,"Missing script undetected");
    require(scene.SaveScene("Project/Scenes/Checks.sc") && saved==p.inspect(scene),"Missing script data lost");
    expect(p.edit(extra,p.buffers().at(extra).revision,support));
    expect(p.saveAll()); expect(p.compile(false));
    require(scene.LoadScene("Project/Scenes/Checks.sc") && saved==p.inspect(scene),"Round trip changed fields");
    auto copy=expect(p.duplicate(scene,id)).value("id","");
    auto& entries=Scripts::find(scene.Authored(),copy)->GetComponent<ComponentScript>(SCRIPT)->entries;
    require(entries[1].fields.at("peer").at("value")==entries[2].instanceId &&
        entries[1].fields.at("objects").at("value")[0]==copy && entries[1].fields.at("lens").at("value")==copy,"Reference remap failed");
    puts("PASS missing script, hierarchy duplication, forward references, private, hidden, enum list, arrays");
    require(scene.LoadScene("Project/Scenes/Checks.sc"),scene.LastError());
    Scripts::find(scene.Authored(),id)->selected=true;
    Scripts::find(scene.Authored(),id)->name="Unsaved";
    auto child=new GameObject("Disposable child");
    Scripts::find(scene.Authored(),id)->AddChildren(child);
    expect(p.attach(scene,child->uuid,"Tests.Reaper"));
    auto authored=p.inspect(scene);
    for (int repeat=0;repeat<2;++repeat) {
        expect(p.control(scene,Control::Play));
        expect(p.control(scene,Control::Pause));
        expect(p.control(scene,Control::Tick));
        expect(p.control(scene,Control::Tick));
        expect(p.control(scene,Control::Resume));
        scene.Step(1.f/30);
        scene.Step(1.f/120);
        scene.Step(1.f/120);
        expect(p.control(scene,Control::Stop));
        std::map<std::string,int> counts;
        std::string order;
        for (auto& m:Scripts::messages) {
            if (m.at("op")=="fault") {
                require(!m.at("value").at("frames").empty() && m.at("value").at("phase")=="Update","Missing stack location");
                counts["fault"]++;
            } else if (m.at("op")=="log") {
                auto text=m.at("value").get<std::string>();
                counts[text]++; order+=text+" ";
            } else throw std::runtime_error(m.dump());
        }
        printf("Lifecycle %s\n",order.c_str());
        require(counts["reaper-disabled"]==1 && counts["reaper-destroyed"]==1 && counts["reaper-quit"]==0,"Runtime destruction");
        require(order.starts_with("Awake1 Awake2 Enable Enable Start Start Fixed Fixed Update Update Disable Late ") &&
            counts["Start"]==2 && counts["Update"]==8 && counts["Fixed"]==9 && counts["Quit"]==2 &&
            counts["Enable"]==4 && counts["Disable"]==4 && counts["Destroy"]==2 && counts["fault"]==2,
            "Unexpected callbacks "+Scripts::messages.dump());
        require(p.inspect(scene)==authored && SceneProperties::Instance()->GetSelectedGO()->uuid==id,"Play state leaked");
    }
    puts("PASS stale references and exception isolation, static reset, fixed steps, enable, destruction and shutdown");
    require(scene.LoadScene("Project/Scenes/Test.sc"),scene.LastError());
    // The static event survives scene replacement within a single session.
    // A missed unsubscribe produces an extra notification in the next scene.
    auto traced=code;
    traced.insert(traced.rfind('}'),R"(
    static event System.Action Pulse;
    void Respond() => Debug.Log("Pulse-" + Scene.Current);
    public override void OnEnable() { Pulse += Respond; Pulse(); }
    public override void OnDisable() { Pulse -= Respond; Debug.Log("Disable-" + Scene.Current); }
    public override void OnDestroy() => Debug.Log("Destroy-" + Scene.Current);
    public override void OnApplicationQuit() => Debug.Log("Quit-" + Scene.Current);
)");
    saveCode(traced);
    expect(p.compile(false));
    for (int repeat=0;repeat<2;++repeat) {
        expect(p.control(scene,Control::Play));
        scene.Step(1.f/60);
        scene.PreUpdate();
        require(scene.CurrentPath()=="Project/Scenes/Second.sc","Editor scene switch failed");
        require(scene.RequestBuildScene(size_t(0)),"Scene index resolution failed");
        scene.PreUpdate();
        require(scene.CurrentPath()=="Project/Scenes/Test.sc","Index switch failed");
        expect(p.control(scene,Control::Stop));
        require(p.inspect(scene)==original,"Switch did not restore original scene");
        std::string sequence;
        for (auto& m:Scripts::messages) {
            require(m.at("op")=="log","Scene lifecycle fault or retained context: "+m.dump());
            sequence+=m.at("value").get<std::string>()+" ";
        }
        printf("Scene lifecycle %s\n",sequence.c_str());
        require(sequence=="Pulse-Test Disable-Test Destroy-Test Pulse-Second Disable-Second Destroy-Second "
            "Pulse-Test Quit-Test Disable-Test Destroy-Test ","Unexpected scene callbacks or duplicate subscriptions");
    }
    saveCode(code);
    expect(p.compile(false));
    auto file=GameFiles::read("Project/Scenes/Test.sc");
    auto source=GameFiles::read("Assets/Probe.material");
    auto edited=Scripts::find(scene.Authored(),id);
    auto component=static_cast<ComponentMaterial*>(edited->CreateComponent(MATERIAL));
    material->ImportFromProject(component);
    shader->SetShaderToMat(component->material);
    auto strength=[](ComponentMaterial* c){
        for (auto u:c->material->uniforms) if (u->name=="strength") return *static_cast<float*>(u->value);
        throw std::runtime_error("Missing test float");
    };
    expect(p.control(scene,Control::Play));
    auto simulated=Scripts::find(SceneProperties::Instance()->root,id)->GetComponent<ComponentMaterial>(MATERIAL);
    require(simulated->material!=component->material && strength(simulated)==.75f && strength(component)==0,"Material shared");
    expect(p.control(scene,Control::Stop));
    require(strength(component)==0 && GameFiles::read("Project/Scenes/Test.sc")==file &&
        GameFiles::read("Assets/Probe.material")==source,"Changed authored files or material");
    puts("PASS isolated material parameter and unchanged authored files");
    puts("PASS scripted editor scene switch and restoration");
}

namespace {
std::string click;
bool down=false, capture=false;
std::map<std::string,ImVec2> controls;
}
void ScriptUI::mark(const char* item)
{
    if (!capture) return;
    auto lo=ImGui::GetItemRectMin(),hi=ImGui::GetItemRectMax();
    controls[item]={(lo.x+hi.x)/2,(lo.y+hi.y)/2};
    if (!strcmp(item,"speed") && ImGui::IsItemVisible()) controls["visibleSpeed"]=controls[item];
}
void ScriptUI::testInput()
{
    if (!capture || click.empty()) return;
    auto& io=ImGui::GetIO();
    auto pos=controls.at(click);

    io.AddMousePosEvent(pos.x,pos.y);
    io.AddMouseButtonEvent(0,down);
    if (!down) click.clear();
    down=!down;
}

void ScriptUiTest(Application& app,int frame)
{
    auto& p=project();
    static int stage=-16;
    auto& io=ImGui::GetIO();
    if (frame==2) {
        require(std::filesystem::exists("ScriptingTest.fixture"),"Run Validate-Scripting.ps1");
        capture=true;
        io.ConfigInputTrickleEventQueue=false;
        auto viewport=ImGui::GetMainViewport();
        ImGui::SetWindowPos("Inspector",{viewport->Pos.x+785,viewport->Pos.y+60});
        ImGui::SetWindowSize("Inspector",{390,674});
        auto camera=SceneProperties::Instance()->root->children.at(0);
        camera->selected=true;
        ScriptUI::open("Assets/Tests/Motion.cs",11,19);
    }
    if (!capture || frame<5) return;
    if (frame>=1150) throw std::runtime_error("UI test timed out at stage "+std::to_string(stage));
    if (stage==-16 && p.busy()) return;
    ++stage;
    auto press=[](const char* name){
        if (!controls.contains(name)) throw std::runtime_error(std::string("Control missing: ")+name);
        click=name;
        down=true;
    };
    if (stage==-15) {
        auto vp=ImGui::GetMainViewport();
        ImGui::SetWindowPos("Code Editor",{vp->Pos.x+8,vp->Pos.y+60});
        ImGui::SetWindowSize("Code Editor",{756,674});
    }
    auto ctrl = [&](ImGuiKey key, bool pressed) {
        io.AddKeyEvent(ImGuiMod_Ctrl,pressed);
        io.AddKeyEvent(key,pressed);
    };
    if (stage==-13 || stage==-12) ctrl(ImGuiKey_Space,stage==-13);
    if (stage==-9) {
        require(controls.contains("Choice/Translate"),"No Translate in completion popup");
        io.AddKeyEvent(ImGuiKey_Escape,true);
    }
    if (stage==-8) io.AddKeyEvent(ImGuiKey_Escape,false);
    if (stage==-7) ScriptUI::open("Assets/Tests/Motion.cs",11,47);
    if (stage==-4 || stage==-3) io.AddKeyEvent(ImGuiKey_F12,stage==-4);
    if (stage==1) {
        require(controls.contains("Line/3"),"Definition did not move to speed");
        puts("PASS ImGui semantic suggestions and Go to Definition");
        press("FileMenu");
    }
    if (stage==4) press("New");
    if (stage==8 && !controls.contains("ConfirmAsset")) {
        static int attempts=0;
        require(++attempts<3,"Could not focus New script");
        ImGui::SetWindowFocus("Code Editor");
        stage=0;
        return;
    }
    if (stage==8) press("ConfirmAsset");
    if (stage==13) {
        require(p.buffers().contains("Assets/NewBehaviour.cs"),"Create dialog did not create");
        io.AddInputCharactersUTF8("// ui test\n");
    }
    if (stage==16) {
        require(p.buffers().at("Assets/NewBehaviour.cs").dirty(),"Text editor did not accept typing");
        ctrl(ImGuiKey_S,true);
    }
    if (stage==17) ctrl(ImGuiKey_S,false);
    if (stage==18) {
        require(!p.buffers().at("Assets/NewBehaviour.cs").dirty(),"Ctrl+S did not persist");
        press("ScriptsMenu");
    }
    if (stage==21) press("Compile");
    if (stage==24 && p.busy()) { --stage; return; }
    if (stage==25) {
        require(p.types().contains("NewBehaviour"),"Compile menu failed "+p.status().dump());
        press("Attach");
    }
    if (stage==30) press("Motion");
    auto probe=SceneProperties::Instance()->root->children.at(0)->GetComponent<ComponentScript>(SCRIPT);
    if (stage==34) {
        require(probe && probe->entries.size()==2,"Inspector attachment failed");
        ImGui::SetWindowFocus("Inspector");
        press("visibleSpeed");
    }
    static std::string source;
    const std::string path="Assets/NewBehaviour.cs";
    if (stage==39) {
        require((probe->entries[1].fields.contains("speed") || probe->entries[0].fields.at("speed").at("value")!=3),
            "Slider did not apply reflected value "+Json(probe->entries).dump());
        require(app.scene->SaveScene("Project/Scenes/UI.sc") && app.scene->LoadScene("Project/Scenes/UI.sc"),"UI scene round trip");
        puts("PASS ImGui create, type, save, compile, attach twice, change reflected slider, save/reopen");
        for (auto& [file,d]:p.buffers()) require(!d.dirty(),"Unexpected unsaved edits to "+file);
        source=p.buffers().at(path).text;
        // Put both issues outside the line numbers visited by previous interactions.
        ScriptUI::open(path);
        expect(p.edit(path,p.buffers().at(path).revision,std::string(21,'\n')+"class Syntax {"));
        require(!p.compile(false).ok,"Expected syntax error");
    }
    if (stage==44) { controls.erase("Line/22"); press("CS1513"); }
    if (stage==50) {
        require(controls.contains("Line/22"),"Clicking syntax error did not navigate");
        expect(p.edit(path,p.buffers().at(path).revision,std::string(25,'\n')+"class Bad { int x = \"X\"; }"));
        require(!p.compile(false).ok,"Expected type error");
    }
    if (stage==55) { controls.erase("Line/26"); press("CS0029"); }
    if (stage==61) {
        require(controls.contains("Line/26"),"Clicking type error did not navigate");
        expect(p.edit(path,p.buffers().at(path).revision,source));
        expect(p.compile(false));
        puts("PASS ImGui syntax and type error navigation and recovery");
        ImGui::SetWindowCollapsed("Code Editor",true);
        auto shader=ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER).at(0);
        EditorProperties::Instance()->codeEditor->OpenShader(shader->GetUUID());
    }
    if (stage==66) {
        require(controls.contains("ActiveShader"),"Shader did not activate");
        io.AddInputCharactersUTF8("// test shader edit\n");
    }
    if (stage==69) {
        controls.erase("ActiveScript");
        ScriptUI::open(path);
    }
    if (stage==73) {
        require(controls.contains("ActiveScript"),"C# tab did not activate");
        auto shader=ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER).at(0);
        controls.erase("ActiveShader");
        EditorProperties::Instance()->codeEditor->OpenShader(shader->GetUUID());
    }
    if (stage==77) {
        require(controls.contains("ActiveShader"),"Shader tab did not reactivate");
        EditorProperties::Instance()->codeEditor->enabled=false;
    }
    if (stage==80) press("CancelClose");
    if (stage==84) {
        require(EditorProperties::Instance()->codeEditor->enabled,"Cancel lost the editor");
        ImGui::SetWindowFocus("Code Editor");
    }
    if (stage==86 || stage==87) ctrl(ImGuiKey_S,stage==86);
    static ImVec2 grip;
    if (stage==90) {
        require(GameFiles::read("Assets/Probe.shader").starts_with("// test shader edit"),"Lost shader edit across tabs");
        puts("PASS mixed GLSL and C# tabs, cancel close and shader save");
        grip=controls.at("ResultsGrip");
        press("ResultsGrip");
    }
    if (stage==91 || stage==96) {
        controls["DragTarget"]={grip.x,grip.y+(stage==91 ? 200.f : 50.f)};
        press("DragTarget");
        controls.erase("Results");
    }
    if (stage==93) controls.erase("Results");
    if (stage==95) {
        require(!controls.contains("Results") && controls.at("ResultsGrip").y>grip.y+100,
            "Dragging down did not hide the results panel");
        press("ResultsGrip");
    }
    if (stage==100) {
        require(controls.contains("Results") && std::abs(controls.at("ResultsGrip").y-grip.y-50)<3,
            "Dragging up did not restore and resize the results panel");
        auto logs=Loggs::Instance();
        bool found=false;
        for (uint i=0;i<logs->Size();++i) {
            std::string_view message=logs->GetString(i);
            if (message.starts_with("C# Compiled") && message.contains("revision") && message.contains("diagnostic(s)")) found=true;
        }
        require(found,"C# build output missing from Console");
        puts("PASS resize, hide, restore Problems panel and C# build output in Console");
        expect(p.edit(path,p.buffers().at(path).revision,source+"\n// discard me"));
        ScriptUI::open(path);
    }
    auto& editor=*EditorProperties::Instance()->codeEditor;
    if (stage==104) editor.enabled=false;
    if (stage==107) press("DiscardClose");
    if (stage==111) {
        require(!editor.enabled && p.buffers().at(path).text==source,"Discard did not restore the script");
        controls.erase("Source");
        controls.erase("ResultsGrip");
        editor.enabled=true;
    }
    if (stage==115) {
        require(controls.contains("ResultsGrip") && !controls.contains("Source"),"Cannot open an empty editor");
        p.setAutoCompile(true);
        expect(p.edit(path,p.buffers().at(path).revision,source+"\n// saved on close"));
        ScriptUI::open(path);
    }
    if (stage==119) editor.enabled=false;
    if (stage==122) press("SaveClose");
    if (stage==126 && p.busy()) { --stage; return; }
    if (stage==127) {
        require(!editor.enabled && GameFiles::read(path).ends_with("// saved on close"),"Save on close failed");
        require(p.status().at("published")==p.version(),"Compilation did not finish while Code Editor was hidden");
        puts("PASS empty editor, discard and save on window close, compile while hidden");
        app.StopEngine();
    }
}
