#include "Application.h"
#include "WindowCodeEditor.h"
#include "ModuleEditor.h"
#include "Loggs.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include "Authoring.h"
#include "GameBuilder.h"
#include "PrefabTests.h"
#include "ApiProbe.h"
#include "PrefabEditor.h"
#include "ModuleScene.h"
#include "GameObject.h"
#include "GameTime.h"
#include "ScriptRuntime.h"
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
#include "Gizmos/Gizmos.h"
#include "GraphicsTest.h"
#include "Renderer.h"
#include "FrameBuffer.h"
#include "ResourceMesh.h"
#include "MeshRenderer.h"
#include "ResourceTexture.h"
#include "ImGuizmo/ImGuizmo.h"
#include <stdexcept>

using namespace Authoring;
namespace {
void require(bool ok,std::string reason) { if (!ok) throw std::runtime_error(reason); }
Json expect(Result r) { if (!r.ok) throw std::runtime_error(r.data.dump()); return r.data; }
}
void GizmoTest(Application& app)
{
    auto& p = project();
    auto& scene = *app.scene;
    while (p.busy()) { p.poll(); SDL_Delay(1); }
    p.setAutoCompile(false);
    const std::string path = "Assets/Probe.cs";
    expect(p.create(path));
    expect(p.edit(path,p.buffers().at(path).revision,R"(using Lightsteam;
public class Probe : Behaviour {
    public float radius = 2;
    public int updates;
    public Mesh mesh;
    public Texture icon;
    bool awake;
    public override void Awake() { awake = true; Debug.Log("awake"); }
    public override void OnDrawGizmos() {
        var p = transform.Position;
        if ((transform.LocalToWorldMatrix.TransformPoint(Vector3.Zero)-p).Length() > .001f)
            throw new System.Exception("Matrix convention");
        if (awake) throw new System.Exception("Gizmo fault");
        try { GameObject.Create("forbidden"); throw new System.Exception("Unexpected creation"); }
        catch (System.InvalidOperationException) {}
        transform.Position = new Vector3(99,99,99);
        Gizmos.Color = new Color(1,0,0);
        Gizmos.DrawText(new Vector2(8,8),"screen");
        Gizmos.DrawLabel(p,"world");
        if (Gizmos.Button(p,10,"edit")) {
            radius++;
            transform.Position = p+Vector3.Right;
        }
    }
    public override void OnDrawGizmosSelected() {
        if (Gizmos.Color.G != 1 || Gizmos.LineWidth != 1 || !Gizmos.DepthTest)
            throw new System.Exception("Style leaked");
        Gizmos.Matrix = transform.LocalToWorldMatrix;
        var o = Vector3.Zero;
        var q = Quaternion.Identity;
        var x = Vector3.Right;
        var y = Vector3.Up;
        var s = new Vector3(1,1,1);
        Gizmos.DrawLine(o,x);
        Gizmos.DrawRay(o,y);
        Gizmos.DrawWireSphere(o,radius);
        Gizmos.DrawWireCube(o,s);
        Gizmos.DrawFrustum(o,q,60,.1f,5,1.5f);
        Gizmos.DrawArc(o,y,x,90,radius);
        Gizmos.DrawBezier(o,x,y,x+y);
        if (mesh == null || icon == null) throw new System.Exception("Typed asset binding");
        Gizmos.DrawMesh(mesh,o,q,s);
        Gizmos.DrawIcon(o,icon);
        _ = Gizmos.PositionHandle(o);
        _ = Gizmos.RotationHandle(q,x);
        _ = Gizmos.ScaleHandle(s,y);
        _ = Gizmos.RadiusHandle(o,radius);
        _ = Gizmos.Slider(o,x);
        _ = Gizmos.FreeMoveHandle(x+y);
    }
    public override void Update() {
        updates++;
        Gizmos.DepthTest=false;
        Gizmos.DrawCube(transform.Position,new Vector3(1,1,1));
    }
    public override void LateUpdate() {
        if (!Gizmos.DepthTest || Gizmos.Button(Vector3.Zero)) throw new System.Exception("Play drawing state");
        Gizmos.DrawSphere(transform.Position,radius);
    }
})"));
    expect(p.saveAll());
    expect(p.compile(false));
    auto parent = new GameObject("Parent");
    auto child = new GameObject("Child");
    scene.Authored()->AddChildren(parent);
    parent->AddChildren(child);
    auto transform = parent->GetComponent<ComponentTransform>(TRANSFORM);
    transform->position = {0,0,4};
    transform->rotation = {0,0,90};
    transform->localScale = {2,2,2};
    auto id = expect(p.attach(scene,child->uuid,"Probe")).value("instanceId","");
    expect(p.setField(scene,id,"radius",5));
    require(!p.setField(scene,id,"mesh","missing").ok, "Invalid mesh accepted");
    auto pool = ResourceProperties::Instance();
    auto mesh = static_cast<ResourceMesh*>(pool->CreateResource("Assets/probe.fbx",RESOURCE_TYPE::MESH));
    auto icon = static_cast<ResourceTexture*>(pool->CreateResource("Assets/probe.tga",RESOURCE_TYPE::TEXTURE));
    pool->resources[mesh->GetUUID()]=mesh;
    pool->resources[icon->GetUUID()]=icon;
    Meshe triangle{};
    triangle.vertices.resize(3);
    triangle.vertices[0].position = {-1,-1,0};
    triangle.vertices[1].position = {1,-1,0};
    triangle.vertices[2].position = {0,1,0};
    triangle.indices = {0,1,2};
    mesh->meshRenderer = new MeshRenderer(std::move(triangle));
    mesh->IncreaseRC();
    uint32_t pixel = 0xff1155cc;
    icon->texture = new TextureData();
    icon->texture->texture.id = Graphics::createTexture(1,1,&pixel);
    icon->IncreaseRC();
    Graphics::uiTexture(icon->texture->texture.id);
    require(!p.setField(scene,id,"mesh",icon->GetUUID()).ok,"Texture accepted as a mesh");
    expect(p.setField(scene,id,"mesh",mesh->GetUUID()));
    expect(p.setField(scene,id,"icon",icon->GetUUID()));
    auto previous = ImGui::GetCurrentContext();
    auto context = ImGui::CreateContext();
    ImGui::SetCurrentContext(context);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {400,400};
    io.ConfigInputTrickleEventQueue = false;
    unsigned char* pixels;
    int width,height;
    io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    Camera camera;
    camera.SetAspectRatio(1);
    auto begin = [&](bool down, float x, float y=200.f, bool game=false) {
        io.AddMousePosEvent(x,y);
        io.AddMouseButtonEvent(0,down);
        ImGui::NewFrame();
        ImGuizmo::BeginFrame();
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Scene",nullptr,ImGuiWindowFlags_NoDecoration);
        if (!game) Gizmos::Begin(camera,{0,0},{400,400},true);
    };
    auto end = [&]() {
        Gizmos::End();
        ImGui::End();
        ImGui::EndFrame();
        return Gizmos::HasGeometry();
    };
    auto frame = [&](bool selected, bool down, float x=20.f) {
        begin(down,x);
        p.drawGizmos(app,selected ? child->uuid : "");
        if (x==200) require(Gizmos::CapturesMouse(),"Missed script button");
        return end();
    };
    require(!frame(false,false) && frame(true,false),"Selected callback missing or unconditionally drawn");
    require(child->GetComponent<ComponentTransform>(TRANSFORM)->position.Equals(float3::zero),"Unsolicited transform assignment");
    expect(p.change(scene,id,Change::Disable));
    require(!frame(true,false),"Disabled script drew gizmos");
    expect(p.change(scene,id,Change::Enable));
    parent->active=false;
    require(!frame(true,false),"Inactive hierarchy drew gizmos");
    parent->active=true;
    frame(true,true,200);
    frame(true,false,200);
    auto& fields = child->GetComponent<ComponentScript>(SCRIPT)->entries[0].fields;
    require(fields.at("radius").at("value")==6, "Button field edit");
    require(child->GetComponent<ComponentTransform>(TRANSFORM)->position.Equals({0,-.5f,0}),"Parent-space edit");
    require(Scripts::messages.empty(),"Edit lifecycle or callback error: "+Scripts::messages.dump());
    require(scene.SaveScene("Project/Scenes/Gizmos.sc"),scene.LastError());
    auto before = p.inspect(scene);
    expect(p.control(scene,Control::Play));
    expect(p.control(scene,Control::Pause));
    expect(p.control(scene,Control::Tick));
    require(frame(false,false) && frame(false,false),"Paused drawing lost");
    expect(p.control(scene,Control::Tick));
    auto live = p.inspect(scene).at("live").at(id);
    require(!live.at("failed").get<bool>() && live.at("values").at("updates")==2,"Gizmo fault stopped gameplay");
    require(Scripts::messages.size()==2 && Scripts::messages.back().at("op")=="fault","Gizmo fault isolation");
    expect(p.control(scene,Control::Stop));
    require(!frame(false,false) && before==p.inspect(scene),"Play state leaked into Edit");
    require(mesh->GetRC()==1 && icon->GetRC()==1,"Gizmo asset reference leaked");
    puts("PASS typed mesh and texture bindings and resource lifetime");
    float3 center(0,0,4);
    for (int type=0; type<3; ++type) {
        auto drag = [&](float x,float y,bool down) {
            begin(down,x,y);
            Gizmos::Matrix = float4x4::FromTRS(center,Quat::identity,float3(2,2,2));
            float3 result;
            if (type==0) result=Gizmos::FreeMoveHandle(float3::zero);
            else if (type==1) result=Gizmos::Slider(float3::zero,float3::unitX);
            else result={Gizmos::RadiusHandle(float3::zero,0),0,0};
            require(Gizmos::CapturesMouse(),"Handle lost capture");
            end();
            return result;
        };
        drag(200,200,true);
        auto moved = drag(250,220,true);
        require(fabsf(moved.x)>.1f && (type==0 ? fabsf(moved.y)>.05f : moved.y==0),
            "Wrong movement constraint for handle " + std::to_string(type));
        drag(250,220,false);
    }
    puts("PASS free movement, slider, radius and matrix conversion");
    fflush(stdout);
    auto local = child->GetComponent<ComponentTransform>(TRANSFORM);
    auto saved = local->position;
    local->position = float3::zero;
    auto tool = [&](int op,float x,float y,bool down) {
        begin(down,x,y);
        Gizmos::TransformHandle(child,op);
        bool captured = Gizmos::CapturesMouse();
        end();
        return captured;
    };
    tool(ImGuizmo::TRANSLATE,200,200,false);
    require(tool(ImGuizmo::TRANSLATE,200,200,true),"Translation capture");
    tool(ImGuizmo::TRANSLATE,240,200,true);
    tool(ImGuizmo::TRANSLATE,240,200,false);
    require(fabsf(local->position.y)>.1f && fabsf(local->position.x)<.001f,"Translation missed parent basis");
    local->position = float3::zero;
    require(tool(ImGuizmo::SCALE,200,200,true),"Scale capture");
    tool(ImGuizmo::SCALE,240,200,true);
    tool(ImGuizmo::SCALE,240,200,false);
    require(local->localScale.x>1 && local->localScale.IsFinite(),"Scale drag");
    local->localScale = float3::one;
    int ring = 60;
    while (ring>10 && !tool(ImGuizmo::ROTATE,200.f+ring,200,false)) --ring;
    require(tool(ImGuizmo::ROTATE,200.f+ring,200,true),"Rotation capture");
    tool(ImGuizmo::ROTATE,200.f+ring,225,true);
    tool(ImGuizmo::ROTATE,200.f+ring,225,false);
    require(local->rotation.IsFinite() && fabsf(local->rotation.z)>1,"Rotation drag");
    local->rotation = float3::zero;
    local->position = saved;
    puts("PASS parented W/E/R drags");

    fflush(stdout);
    ImGui::SetCurrentContext(previous);
    camera.SetRenderer({400,400});
    Camera gameCamera;
    gameCamera.SetRenderer({400,400});
    for (int i=0; i<7; ++i) {
        if (i==2) {
            const auto count=Graphics::frameCount();
            for (int skip=0; skip<3; ++skip) {
                Graphics::Test::inject(Graphics::Test::Fault::NoDrawable);
                auto skipped=Graphics::beginFrame();
                require(skipped.status==Graphics::FrameStatus::Skipped,"Expected skipped gizmo frame");
                ImGui::SetCurrentContext(context);
                begin(false,20);
                Gizmos::DrawLine({-1,0,2},{1,0,2});
                end();
                ImGui::SetCurrentContext(previous);
                require(Gizmos::HasGeometry(),"Missing test line");
                camera.renderer->Render(false);
                Graphics::present(skipped,nullptr);
                require(!Gizmos::HasGeometry() && Graphics::frameCount()==count,"Skipped gizmo retained or counted");
            }
            puts("PASS RND-001 skipped gizmo geometry discarded");
        }
        auto frame = Graphics::beginFrame();
        require(frame.recording(),"Gizmo pixel test requires a drawable frame");
        ImGui::SetCurrentContext(context);
        begin(false,20);
        Gizmos::Color = float4(1,0,0,1);
        Gizmos::DrawCube({0,0,2},{1,1,1});
        Gizmos::Color = float4(0,0,1,1);
        Gizmos::DrawSphere(center,1);
        Gizmos::DepthTest = i%2 == 0;
        Gizmos::Color = float4(0,1,0,1);
        Gizmos::LineWidth = 6;
        Gizmos::DrawLine({-1,.04f,5},{1,.04f,5});
        if (i==6) {
            Gizmos::Color = float4(0,0,1,.5f);
            Gizmos::DrawLine({-1,0,1},{1,0,1});
        }
        if (i==4) {
            Gizmos::Color = float4(1,1,0,1);
            Gizmos::DrawMesh(mesh,{0,0,1},Quat::identity,float3::one);
        }
        Gizmos::End();
        Gizmos::Begin(gameCamera,{0,0},{400,400},true,true);
        Gizmos::Color = float4(1,0,1,1);
        Gizmos::DrawSphere(center,1);
        end();
        ImGui::SetCurrentContext(previous);
        auto target = camera.renderer->GetFrameBufffer()->texture();
        camera.renderer->Render(false);
        gameCamera.renderer->Render(true);
        Graphics::present(frame,nullptr);
        require(Graphics::readCenter(gameCamera.renderer->GetFrameBufffer()->texture())==0xffff00ffu,
            "Game and Scene geometry mixed");
        auto pixel=Graphics::readCenter(target);
        if (i==6) require(((pixel>>16)&255)>=127 && ((pixel>>16)&255)<=128 &&
            (pixel&255)>=127 && (pixel&255)<=128,"Alpha blend mismatch");
        else require(pixel==(i==4 ? 0xff00ffffu : i%2 == 0 ? 0xff0000ffu : 0xff00ff00u),
            "Depth or line width mismatch: "+std::to_string(pixel));
    }
    puts("PASS Vulkan gizmo depth, alpha, color, mesh, line width and frame reuse");
    fflush(stdout);
    require(scene.LoadScene("Project/Scenes/Gizmos.sc") && before==p.inspect(scene),"Gizmo save and reload");
    puts("PASS Gizmos callbacks, selection, parented button, field persistence, Pause, Stop and fault isolation");

    require(scene.LoadScene("Project/Scenes/Main.sc"),scene.LastError());
    const std::string gamePath = "Assets/GameProbe.cs";
    expect(p.create(gamePath));
    expect(p.edit(gamePath,p.buffers().at(gamePath).revision,R"(using Lightsteam;
public class GameProbe : Behaviour {
    public int frames, clicks, leaked, right, updates, sceneFrames;
    public bool fail;
    public Mesh shape;
    public Texture badge;
    public override void OnDrawGameGizmos() {
        frames++;
        if (fail && frames == 5) throw new System.Exception("Game gizmo fault");
        var p = new Vector3(0,0,4);
        if (fail && frames == 4) {
            Gizmos.DrawLine(p, p + Vector3.Right);
            Gizmos.DrawLine(p, p + Vector3.Up);
            return;
        }
        Gizmos.Color = new Color(1,0,1);
        var back = new Vector3(0,0,-4);
        var scale = new Vector3(1,1,1);
        Gizmos.DrawIcon(p,badge);
        Gizmos.DrawIcon(back,badge);
        Gizmos.DrawMesh(shape,p,Quaternion.Identity,scale);
        Gizmos.DrawMesh(shape,back,Quaternion.Identity,scale);
        Gizmos.DrawText(new Vector2(8,8),"Game");
        Gizmos.DrawLabel(p,"Control");
        if (Gizmos.Button(p,10)) {
            clicks++;
            GameObject.Find("Target").transform.Position = new Vector3(1,0,0);
        }
        _ = Gizmos.PositionHandle(new Vector3(1,0,4));
    }
    public override void OnDrawGizmos() { sceneFrames++; }
    public override void Update() {
        updates++;
        if (Input.GetMouseButton(MouseButton.Left) || Input.GetMouseButtonUp(MouseButton.Left)) leaked++;
        if (Input.GetMouseButton(MouseButton.Right)) right++;
    }
})"));
    expect(p.saveAll());
    expect(p.compile(false));
    auto target = new GameObject("Target");
    scene.Authored()->AddChildren(target);
    auto gameId = expect(p.attach(scene,scene.Authored()->children.front()->uuid,"GameProbe")).value("instanceId","");
    auto cube = Json::parse(GameFiles::read("Packages/Primitives/cube.fbx.meta")).at("Model Meshes").at(0).at("Uuid");
    auto badge = Json::parse(GameFiles::read("Assets/GameIcon.png.meta")).at("UUID");
    expect(p.setField(scene,gameId,"shape",cube));
    expect(p.setField(scene,gameId,"badge",badge));
    const std::string level = "Project/Scenes/GameProbe.sc";
    require(scene.SaveScene(level),scene.LastError());
    // The isolated ImGui input context has no Vulkan texture backend.
    expect(p.resetField(scene,gameId,"badge"));
    expect(p.setField(scene,gameId,"fail",true));
    expect(p.control(scene,Control::Play));
    require(Scripts::hasGameGizmos(),"Missing game gizmo registration");
    ImGui::SetCurrentContext(context);
    auto play = [&](int left,float x=200.f) {
        Json input={{"mouse",{{"1",left},{"3",2}}}};
        Scripts::syntheticInput=&input;
        begin(left==1 || left==2,x,200,true);
        Scripts::drawGameGizmos(camera,0,0,400,400,true);
        ImGui::End();
        ImGui::EndFrame();
        if (!GameTime::IsPaused()) scene.Step(.016f);
        Scripts::syntheticInput=nullptr;
        return Gizmos::HasGeometry(true);
    };
    auto values = [&]() { return p.inspect(scene).at("live").at(gameId).at("values"); };
    require(play(1) && play(2,340) && play(3),"Game drawing missing");
    auto stats=values();
    require(stats.at("leaked")==0 && stats.at("right")==3 && stats.at("clicks")==1,
        "Input ownership: "+stats.dump());
    require(Scripts::find(SceneProperties::Instance()->root,target->uuid)->GetComponent<ComponentTransform>(TRANSFORM)
        ->position.x==1,"Game handle could not move another object");
    expect(p.control(scene,Control::Pause));
    require(play(1) && play(3) && values()==stats,"Paused game callback or input ran");
    expect(p.control(scene,Control::Resume));
    Scripts::beginGameFrame();
    require(play(1,20),"Batched game lines missing at callback end");
    require(!play(3,20) && !play(0),"Game gizmo fault did not stop callbacks");
    begin(false,20);
    p.drawGizmos(app,"");
    end();
    stats=values();
    require(stats.at("frames")==5 && stats.at("updates")==6 && stats.at("sceneFrames")==1 &&
        stats.at("leaked")==2 && Scripts::messages.size()==1 && Scripts::messages.front().at("op")=="fault",
        "Game callback isolation: "+stats.dump()+" "+Scripts::messages.dump());
    expect(p.control(scene,Control::Stop));
    require(!Scripts::hasGameGizmos() && target->GetComponent<ComponentTransform>(TRANSFORM)->position.x==0,
        "Game gizmos leaked into Edit");
    ImGui::DestroyContext(context);
    ImGui::SetCurrentContext(previous);
    puts("PASS Game gizmo input ownership, live changes, Pause, Stop and fault isolation");
    fflush(stdout);
    GameBuilder::Settings settings;
    settings.game.product = "GameProbe";
    settings.game.scenes = {level};
    auto exe = GameBuilder::build(settings);
    SDL_setenv_unsafe("LIGHTSTEAM_VERIFY_BUILD","1",1);
    GameBuilder::launch(exe);
    puts("PASS exported game rendered gizmo-only scene");
    expect(p.setField(scene,gameId,"badge",badge));
    expect(p.setField(scene,gameId,"fail",false));
    expect(p.control(scene,Control::Play));
    auto show = [&](const char* title) {
        ImGui::SetWindowFocus(title);
        for (int i=0; i<3; ++i) require(app.Update()==UPDATE_CONTINUE,"Editor frame failed");
    };
    show("Game");
    stats=values();
    require(stats.at("frames")>0 && stats.at("updates")==3,"Game tab skipped callback: "+stats.dump());
    require(app.Update()==UPDATE_CONTINUE && values().at("frames")==stats.at("frames").get<int>()+1,
        "Expected one callback per visible Game frame");
    expect(p.control(scene,Control::Pause));
    stats=values();
    require(app.Update()==UPDATE_CONTINUE && values()==stats,"Game tab ran during Pause");
    expect(p.control(scene,Control::Resume));
    show("Scene");
    stats=values();
    require(app.Update()==UPDATE_CONTINUE && values().at("frames")==stats.at("frames") &&
        values().at("updates")==stats.at("updates").get<int>()+1,"Hidden Game tab ran or stalled gameplay");
    expect(p.control(scene,Control::Stop));
    require(pool->Find<ResourceTexture>(badge.get<std::string>().c_str())->GetRC()==0,
        "Game icon reference survived Stop");
    puts("PASS editor Game tab visibility, simulation timing and paused frame");
}

void PhysicsQueryTest();
void PhysicsScriptTest(Application&);
void ScriptTest(Application& app, int frame)
{
    if (frame!=3) return;
    require(std::filesystem::exists("ScriptingTest.fixture"),"Run Validate-Scripting.ps1 in a disposable project");
    auto& p=project();
    auto& scene=*app.scene;
    const bool apiTest=GameFiles::read("ScriptingTest.fixture")=="api";
    if (apiTest) scene.NewScene();
    PhysicsQueryTest();
    PrefabTest();
    if (apiTest) PrefabEditor::test(scene);
    auto camera=new GameObject("Probe");
    scene.Authored()->AddChildren(camera);
    camera->CreateComponent(CAMERA);
    auto resources=ResourceProperties::Instance();
    auto shader=resources->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER).at(0);
    auto material=resources->GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL).at(0);
    for (auto asset:resources->GetResourcePool<ResourceMaterial>(RESOURCE_TYPE::MATERIAL))
        if (asset->GetAssetsFile()=="Assets/Probe.material") material=asset;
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
    public override void Start() => CheckMathAndCamera();
    static void Check(bool ok,string message) {
        if (!ok) throw new System.Exception(message);
    }
    static void Near(Vector3 a,Vector3 b) {
        Check(Vector3.Distance(a,b)<.001f,$"Expected {a} near {b}");
    }
    void CheckMathAndCamera() {
        Check(new Vector2(3,4).Length()==5 && Vector2.Zero.Normalized()==Vector2.Zero,"Vector2");
        Check(Mathf.Clamp01(2)==1 && Mathf.SmoothStep(0,1,.5f)==.5f && Mathf.Repeat(-1,4)==3 &&
            Mathf.PingPong(5,4)==3 && Mathf.MoveTowards(1,2,4)==2,"Mathf");
        Check(Color.Lerp(Color.Red,Color.Blue,.5f)==new Color(.5f,0,.5f),"Color");
        Check(Mathf.Approximately(Lightsteam.Random.OnUnitSphere.Length(),1) &&
            Lightsteam.Random.InsideUnitSphere.Length()<=1.00001f,"Sphere sample");
        Near(Vector3.Reflect(Vector3.Down,Vector3.Up),Vector3.Up);
        Near(Vector3.MoveTowards(Vector3.Zero,Vector3.One,2),Vector3.One);
        Check(Mathf.Approximately(Vector3.Angle(Vector3.Right,Vector3.Up),90),"Angle");
        var q = Quaternion.Euler(0,90,0);
        Near(q*Vector3.Forward,Vector3.Right);
        Near(Quaternion.Inverse(q)*Vector3.Right,Vector3.Forward);
        Near(Quaternion.Slerp(Quaternion.Identity,q,.5f)*Vector3.Forward,(Vector3.Forward+Vector3.Right).Normalized());
        Near(Quaternion.LookRotation(Vector3.Up)*Vector3.Forward,Vector3.Up);
        var t = transform;
        var originalPosition=t.LocalPosition;
        var originalEuler=t.EulerAngles;
        var originalScale=t.LocalScale;
        t.LocalPosition=new Vector3(3,5,7);
        t.LocalScale=new Vector3(2,3,4);
        t.EulerAngles=new Vector3(17,29,-5);
        var matrix=Matrix4x4.TRS(t.LocalPosition,Quaternion.Euler(t.EulerAngles),t.LocalScale);
        Near(t.TransformPoint(Vector3.One),matrix.TransformPoint(Vector3.One));
        Near(t.InverseTransformPoint(t.TransformPoint(Vector3.Right)),Vector3.Right);
        Near(matrix.Transpose.Transpose.TransformDirection(Vector3.Up),3*t.Up);
        Near(t.TransformDirection(Vector3.Forward),t.Forward);
        t.LookAt(t.Position+Vector3.Forward);
        t.RotateAround(t.Position-Vector3.Forward,Vector3.Up,45);
        Near(t.Forward,(Vector3.Forward+Vector3.Right).Normalized());
        var camera=gameObject.GetComponent<Camera>();
        var center=new Vector2(Screen.Width*.5f,Screen.Height*.5f);
        Check(center.X>0 && center.Y>0 && Mathf.Approximately(camera.Aspect,center.X/center.Y),"Game viewport");
        Near(camera.Forward,-t.Forward);
        var ray=camera.ScreenPointToRay(center);
        Near(ray.Direction,camera.Forward);
        Near(ray.Origin,t.Position+camera.Forward*camera.NearClipPlane);
        var world=t.Position+camera.Forward*5;
        Near(camera.ViewMatrix.TransformPoint(world),5*Vector3.Back);
        var point=new Vector3(center.X*.5f,center.Y*.25f,4);
        var fromPixel=camera.ScreenToWorldPoint(point);
        Check(Vector3.Distance(camera.WorldToScreenPoint(fromPixel),point)<.02f,"Camera projection round trip");
        Check(camera.IsVisible(new Bounds(world,Vector3.One)),"Visible bounds");
        float oldNear=camera.NearClipPlane;
        camera.NearClipPlane=.25f;
        Check(camera.NearClipPlane==.25f && camera.FarClipPlane>oldNear,"Clip planes");
        camera.NearClipPlane=oldNear;
        t.LocalPosition=originalPosition;
        t.EulerAngles=originalEuler;
        t.LocalScale=originalScale;
        Check(Application.IsPlaying && Application.ProductName=="ScriptGame" && Application.Version.Length>0,"Player settings");
        Check(Time.FrameCount>=0 && Graphics.DeviceName.Length>0 && Graphics.ApiVersion.Length>0,"Player state");
        Debug.DrawRay(ray.Origin,ray.Direction,Color.Green,.1f);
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
    puts("PASS math, transforms, Game camera projection and player settings");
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
    const auto shaderReferences=shader->GetRC();
    {
        nlohmann::JsonData saved;
        saved.SetString("Shader Uuid",shader->GetUUID());
        saved.SetString("UUID","repair-probe");
        saved.SetString("Name","Repair");
        saved.data["Uniforms"]={{{"Name","strength"},{"Type",Graphics::Float},{"Value",0.625f}},
                                {{"Name","future"},{"Type",Graphics::Int},{"Value",42}}};
        auto malformed=saved;
        malformed.data["Uniforms"][0]["Value"]="broken";
        Material probe,invalid;
        auto unavailable=resources->resources.extract(shader->GetUUID());
        require(!unavailable.empty(),"Probe shader unavailable");
        try { probe.Load(saved); invalid.Load(malformed); }
        catch (...) { resources->resources.insert(std::move(unavailable)); throw; }
        resources->resources.insert(std::move(unavailable));
        require(probe.missingShader==shader->GetUUID() && saved.data["Uniforms"]==probe.SerializedUniforms(),
            "Missing shader values were lost");
        probe.Save("Project/repair-probe.material");
        auto written=nlohmann::ordered_json::parse(GameFiles::read("Project/repair-probe.material"));
        require(written.at("Shader Uuid")==shader->GetUUID() && written.at("Uniforms")==saved.data["Uniforms"],
            "Manual save overwrote unresolved values");
        bool rejected=false;
        try { shader->SetShaderToMat(&invalid); } catch (const std::runtime_error&) { rejected=true; }
        require(rejected && invalid.missingShader==shader->GetUUID() && shader->GetRC()==shaderReferences &&
            malformed.data["Uniforms"]==invalid.SerializedUniforms(),"Invalid shader repair changed material");
        shader->SetShaderToMat(&probe);
        bool restored=false;
        for (auto* u:probe.uniforms) if (u->name=="strength") restored=*static_cast<float*>(u->value)==.625f;
        auto fields=probe.SerializedUniforms();
        require(restored && probe.missingShader.empty() && !fields.empty() && fields.front()==saved.data["Uniforms"][1] &&
            shader->GetRC()==shaderReferences+1,"Failed to rebind matching shader values");
    }
    require(shader->GetRC()==shaderReferences,"Shader reference leaked on repair");
    puts("PASS missing shader, matching values, retained fields and reference release");
    puts("PASS isolated material parameter and unchanged authored files");
    puts("PASS scripted editor scene switch and restoration");
    if (!apiTest) return;
    PhysicsScriptTest(app);
    scene.NewScene();
    auto host=new GameObject("Host");
    scene.Authored()->AddChildren(host);
    host->CreateComponent(CAMERA);
    std::string probe="Assets/ApiProbe.cs";
    expect(p.create(probe));
    expect(p.edit(probe,p.buffers().at(probe).revision,apiProbe));
    expect(p.saveAll());
    expect(p.compile(false));
    auto dependency=new GameObject("Required",false);
    host->AddChildren(dependency);
    expect(p.attach(scene,dependency->uuid,"Counter"));
    require(dependency->GetComponent(TRANSFORM) && dependency->GetComponent(MESH_RENDERER) && !p.attach(scene,dependency->uuid,"Counter").ok,
        "Inspector did not enforce component attributes");
    host->RemoveChildren(dependency);
    delete dependency;
    auto instance=expect(p.attach(scene,host->uuid,"ApiProbe")).value("instanceId","");
    auto prefab=Json::parse(GameFiles::read("Assets/Example.prefab.meta")).at("UUID");
    expect(p.setField(scene,instance,"template",prefab));
    expect(p.setField(scene,instance,"surface",material->GetUUID()));
    settings.game.scenes={"Project/Scenes/Api.sc"};
    GameBuilder::saveSettings(settings);
    require(scene.SaveScene(settings.game.scenes[0]),scene.LastError());
    expect(p.control(scene,Control::Play));
    for (int i=0;i<6;++i) scene.Step(1.f/60);
    bool passed=false;
    int removed=0;
    for (auto& m:Scripts::messages) {
        require(m.at("op")!="fault",m.dump());
        if (m.at("value")=="API verified") passed=true;
        if (m.at("value")=="Counter removed") ++removed;
    }
    require(passed && removed==2,Scripts::messages.dump());
    expect(p.control(scene,Control::Stop));
    puts("PASS component lifecycle, primitives, asset binding, prefab spawn, clone and discovery");
    fflush(stdout);
    auto exe=GameBuilder::build(settings);
    SDL_setenv_unsafe("LIGHTSTEAM_VERIFY_BUILD","1",1);
    GameBuilder::launch(exe);
    require(GameFiles::read(exe.parent_path()/"api-pass.txt")=="passed","Exported script probe did not finish");
    puts("PASS exported API probe");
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
    if (!strcmp(item,"CancelClose")) ImGui::SetWindowFocus();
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
        ImGui::SetWindowSize("Inspector",{390,viewport->Size.y-80});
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
    if (stage==25) ImGui::SetWindowFocus("Inspector");
    if (stage==26) {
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
        require(EditorProperties::Instance()->codeEditor->enabled && ImGui::GetCurrentContext()->OpenPopupStack.empty(),
            "Cancel did not return to the editor");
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
