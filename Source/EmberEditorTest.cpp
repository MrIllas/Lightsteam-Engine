#include "Application.h"
#include "ModuleEditor.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"
#include "WindowCodeEditor.h"
#include "WindowAIChat.h"
#include "WindowDocs.h"
#include "WindowGame.h"
#include "Authoring.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "ComponentTransform.h"
#include "ProjectCatalog.h"
#include "GameConfig.h"

// --ember-test runs in a newly created disposable project with no provider requests.
void EmberEditorTest(Application& app,int frame)
{
    using J = Ember::Json;
    auto& editor = *app.editor;
    auto& commands = editor.ember->chats.editor;
    auto check = [](bool valid, const char* message) {
        if (!valid) throw std::runtime_error(message);
    };
    if (frame!=3) {
        auto& chats=editor.ember->chats;
        static ImGuiID overlay=0;
        static std::map<ImGuiID,ImGuiID> selectedTabs;
        static ImGuiID initialFocus=0;
        static int openedMarkdown=0;
        if (frame==6) {
            ImGui::GetIO().AddKeyEvent(ImGuiKey_F1,false);
            pugi::xml_document settings;
            auto saved = settings.append_child("Docs");
            editor.docs->Save(saved);
            check(std::string_view(saved.attribute("page").as_string())=="Editor/Inspector.md",
                "F1 did not open Inspector help");
            saved.attribute("scroll") = 135.f;
            editor.docs->Load(saved);
            auto restored = settings.append_child("Restored");
            editor.docs->Save(restored);
            check(restored.attribute("scroll").as_float()==135.f &&
                std::string_view(restored.child("Open").attribute("folder").as_string())=="Editor",
                "Docs reading position or categories were lost");
            editor.docs->quote("Inspector selection",true);
            check(chats.current().draft.contains("Inspector selection") && !chats.current().job,
                "Ask Ember failed to prepare a draft");
            editor.docs->quote("More details",false);
            check(chats.current().draft.contains("Inspector selection") &&
                chats.current().draft.contains("More details") && !chats.current().job,
                "Add to Chat replaced or sent the draft");
            auto* docs = ImGui::FindWindowByName("Docs");
            auto* scene = ImGui::FindWindowByName("Scene");
            check(docs && scene && docs->DockId && docs->DockId == scene->DockId && docs->Active,
                "Docs did not open alongside Scene");
            editor.docs->enabled=false;
            ImGui::SetWindowFocus("Scene");
            puts("Docs window, API search, section links and Ember context passed");
            if (auto* focused=ImGui::GetCurrentContext()->NavWindow) initialFocus=focused->RootWindow->ID;
            for (auto panel:Ember::panels) {
                auto* w=ImGui::FindWindowByName(panel.title);
                if (w && w->Active && w->DockNode && w->DockNode->VisibleWindow==w)
                    selectedTabs[w->DockNode->ID]=w->ID;
            }
            ImGuiContextHook hook{};
            hook.Type=ImGuiContextHookType_EndFramePre;
            hook.UserData=&editor;
            hook.Callback=[](ImGuiContext* context,ImGuiContextHook* hook) {
                auto* editor=static_cast<ModuleEditor*>(hook->UserData);
                if (editor->PanelByTitle("Hierarchy")->enabled || editor->PanelByTitle("Code Editor")->enabled)
                    throw std::runtime_error("Capture temporarily revealed a hidden window.");
                if (initialFocus && context->NavWindow && context->NavWindow->RootWindow->ID!=initialFocus)
                    throw std::runtime_error("Capture temporarily stole keyboard focus.");
                auto* vp=ImGui::GetMainViewport();
                ImGui::GetForegroundDrawList(vp)->AddRectFilled(vp->Pos,{vp->Pos.x+vp->Size.x,vp->Pos.y+vp->Size.y},
                    IM_COL32(251,3,179,255));
            };
            overlay=ImGui::AddContextHook(ImGui::GetCurrentContext(),&hook);
            Ember::Profile profile;
            profile.name="Offline capture";
            profile.provider=Ember::Provider::LMStudio;
            profile.endpoint=Ember::defaultEndpoint(profile.provider);
            profile.model="text-only";
            check(editor.ai->save(profile,{},false,true).empty() && editor.ai->enable(true).empty(),"Offline setup failed");
            chats.sync();
            editor.ember->browser.visible=false;
            chats.current().draft="Take screenshots of the Scene, Hierarchy, Code Editor, Inspector, Game, Console, Library, Configuration, Project Settings, About and Ember windows";
            check(chats.send() && !chats.current().job && chats.current().turns.back().plan.blocked,"Screenshot preflight missing");
            chats.grant(false);
            check(app.scene->Locked(),"Active Ember conversation did not lock scene switching");
            auto generation=app.scene->generation;
            app.scene->NewScene();
            check(generation==app.scene->generation,"New Scene bypassed the lock");
            return;
        }
        auto& chat=chats.current();
        auto& turn=chat.turns.back();
        if (frame==110) {
            openedMarkdown = ImGui::GetFrameCount();
            EditorProperties::Instance()->codeEditor->OpenDocument("Assets/Tests/Plan.MD");
            check(!chat.busy() && turn.error.contains("restricted panel") && turn.generated.empty(),
                "Ember capture leaked a previously authorized panel");
            printf("Verified revoked permissions inside Ember\n");
            chat.draft="Takea  screenshot of the game scene";
            check(chats.send() && !chat.job,"Edit mode screenshot used a provider");
            return;
        }
        if (!turn.error.empty()) throw std::runtime_error(turn.error);
        check(!chat.busy() && !chat.job && turn.localCapture,"Local screenshot did not finish");
        if (frame==94 || frame==124) {
            auto& args=turn.plan.steps.front().args;
            check(turn.generated.size()==1 && args.at("window")==(frame==94?"Game":"Scene") &&
                  args.at("mode")=="viewport","Wrong game scene viewport");
            if (frame==124) {
                auto rendered = [&](const char* child) {
                    for (auto* panel : ImGui::GetCurrentContext()->Windows)
                        if (strstr(panel->Name, child) && panel->LastFrameActive > openedMarkdown &&
                            panel->ContentSize.y > 0) return true;
                    return false;
                };
                check(rendered("##MarkdownSource") && rendered("##MarkdownPreview"),
                    "Markdown split preview did not render");
                EditorProperties::Instance()->codeEditor->OpenDocument("Assets/Tests/Notes.TXT");
                chat.draft="show me the screenshot";
                check(chats.send() && !chat.job,"Screenshot replay used a provider");
            } else {
                ImGui::RemoveContextHook(ImGui::GetCurrentContext(),overlay);
                auto& file=chats.vault.byId(turn.generated.front());
                check(file.sourceWindows==Ember::Access::Game && turn.plan.steps.front().result.contains("Live Game"),
                    "Visible Game was replaced by the background preview");
                auto pic=Ember::picture(chats.vault.path(file));
                auto center=(size_t(pic.height/2)*pic.width+pic.width/2)*4;
                check(pic.rgba.at(center)==255 && pic.rgba.at(center+1)==0 && pic.rgba.at(center+2)==255,
                    "Game viewport lost its overlay");
                commands.execute({"stop",J::object()});
                chat.draft="Take a screenshot of Ember";
                check(chats.send() && chat.turns.back().plan.blocked==Ember::Access::Chat,"Expected Ember permission");
                chats.grant(false);
            }
            return;
        }
        if (frame==128) {
            bool plainEditor = false;
            for (auto* panel : ImGui::GetCurrentContext()->Windows) {
                if (!panel->Active) continue;
                if (strstr(panel->Name, "Code Editor/TextEditor_")) plainEditor = true;
                check(!strstr(panel->Name, "##MarkdownPreview"), "TXT showed a Markdown preview");
            }
            check(plainEditor, "TXT did not open a single text editor");
            check(turn.generated==chat.turns.at(chat.turns.size()-2).generated &&
                turn.plan.steps.front().action=="show_screenshot","Screenshot replay did not use the original file");
            printf("Verified game scene routing during Play and editing, and local screenshot replay\n");
            return;
        }
        check(turn.generated.size()==(frame==68?11:2),"Incomplete screenshot batch");
        for (auto& id:turn.generated) {
            auto& file=chats.vault.byId(id);
            auto pic=Ember::picture(chats.vault.path(file));
            check(file.sourceWindows && pic.width>10 && pic.height>10,"Invalid screenshot dimensions or access");
            if (frame==68) {
                auto offset=(size_t(pic.height/2)*pic.width+pic.width/2)*4;
                check(pic.rgba[offset]!=251 || pic.rgba[offset+1]!=3 || pic.rgba[offset+2]!=179,
                    "Unrelated foreground overlay appeared in capture");
                bool detail=false;
                for (size_t i=4;i<pic.rgba.size();++i) if (pic.rgba[i]!=pic.rgba[i%4]) {detail=true;break;}
                check(detail,"Blank window screenshot");
            }
            printf("Verified %s %dx%d\n",file.name.c_str(),pic.width,pic.height);
        }
        check(!editor.PanelByTitle("Hierarchy")->enabled && !editor.PanelByTitle("Code Editor")->enabled,
            "Capture left hidden panels open");
        if (frame==68) {
            check(!app.scene->Locked(),"Scene switching stayed locked after completion");
            check(!editor.ember->notice.empty(),"Missing quiet completion notice for an unfocused Ember window");
            ImGui::RemoveContextHook(ImGui::GetCurrentContext(),overlay);
            for (auto [node,tab]:selectedTabs) {
                auto* dock=ImGui::DockContextFindNodeByID(ImGui::GetCurrentContext(),node);
                check(dock && dock->VisibleWindow && dock->VisibleWindow->ID==tab,"Capture changed dock tab selection");
            }
            auto* focused=ImGui::GetCurrentContext()->NavWindow;
            check(!initialFocus || (focused && focused->RootWindow->ID==initialFocus),"Capture changed window focus");
            printf("Verified %zu dock selections and editor focus\n",selectedTabs.size());
            commands.execute({"play",J::object()});
            Ember::Step isolated{"play",{{"frames",2}}};
            J background;
            while (!commands.background(chat.id,isolated,background)) SDL_Delay(5);
            check(commands.simulation(chat.id).contains("camera"),"Missing simulation camera");
            editor.PanelByTitle("Game")->enabled=false;
            chat.draft="Take clean screenshots of the Scene and Game viewports";
            check(chats.send() && !chat.job,"Viewport capture used the provider");
        } else {
            auto state=commands.execute({"game_state",J::object()});
            check(chats.vault.byId(turn.generated.back()).sourceWindows & Ember::Access::Code,
                "The background Game screenshot did not retain the simulation permissions");
            check(state.at("playing") && !state.at("paused") && state.at("frame")>0,"Capture interrupted gameplay");
            check(turn.plan.steps.back().result.contains("Hidden Game"),"Missing hidden Game preview warning");
            auto* game=static_cast<WindowGame*>(editor.PanelByTitle("Game"));
            game->enabled=true;
            ImGui::SetWindowFocus("Game");
            // Draw a marker in the same list as game gizmos while isolated Play is still active.
            ImGuiContextHook marker{};
            marker.Type=ImGuiContextHookType_EndFramePre;
            marker.UserData=game;
            marker.Callback=[](ImGuiContext*,ImGuiContextHook* hook) {
                auto* w=ImGui::FindWindowByName("Game");
                if (!w || !w->Active || w->Hidden) return;
                auto area=static_cast<WindowGame*>(hook->UserData)->VisibleViewport();
                auto p=area.GetCenter();
                w->DrawList->PushClipRect(area.Min,area.Max);
                w->DrawList->AddRectFilled({p.x-8,p.y-8},{p.x+8,p.y+8},IM_COL32(255,0,255,255));
                w->DrawList->PopClipRect();
            };
            overlay=ImGui::AddContextHook(ImGui::GetCurrentContext(),&marker);
            printf("Verified capture during Play\n");
            chat.draft="Takea  screenshot of the game scene";
            check(chats.send() && !chat.job,"Play screenshot used a provider");
        }
        return;
    }
    check(ImGui::GetCurrentContext()->GetLabelIcon("Ember.Activity") != ImTextureID_Invalid,
        "Ember activity sprite did not load");
    auto command = [&](std::string action, J args) {
        Ember::Plan plan;
        J step = {{"action",action},{"args",args}};
        Ember::appendPlan(plan, {{"id", "engine_plan", {{"steps", J::array({step})},
            {"windows", J::array()}, {"follow_up", false}}}});
        return plan.steps.front();
    };
    auto run = [&](std::string action, J args) {
        auto step = command(action,args);
        check(step.approval.empty() && commands.review(step).empty(), "Unexpected approval requirement");
        return commands.execute(step);
    };
    for (auto panel : Ember::panels) {
        auto* window = editor.PanelByTitle(panel.title);
        check(window, "Unknown window in permission settings");
        const auto initial = window->enabled;
        for (bool open : {!initial,initial}) {
            auto step = command("window",{{"window",panel.title},{"open",open}});
            check(step.needs == panel.bit, "Wrong permission for window");
            commands.execute(step);
            check(window->enabled == open, "Window visibility did not change");
        }
    }
    run("window",{{"window","Code Editor"},{"open",false}});
    run("window",{{"window","Hierarchy"},{"open",false}});
    J probe;
    if (std::filesystem::is_regular_file("cube.fbx")) {
        auto model = command("import_asset",{{"source",Projects::utf8(std::filesystem::absolute("cube.fbx"))},
                                             {"path","Assets/Probe.fbx"}});
        check(!model.approval.empty(), "Missing import confirmation");
        model.state=Ember::Step::Approved;
        J imported;
        while (!commands.background(90,model,imported)) SDL_Delay(1);
        check(imported=="Assets/Probe.fbx","Background import failed");
        app.resources->PreUpdate();
        probe = run("place_model",{{"path","Assets/Probe.fbx"},{"name","Ember probe"}});
        printf("Imported and placed the FBX fixture\n");
    } else probe = run("create_object",{{"name","Ember probe"}});
    auto id = probe.at("id");
    run("transform",{{"object",id},{"rotation",{0,45,0}}});
    check(run("inspect",{{"object",id}}).at("Name") == "Ember probe", "Missing scene edit");
    auto* userSelection=SceneProperties::Instance()->GetSelectedGO();
    const auto position=CameraProperties::Instance()->editorCamera.frustum.pos;
    run("select_object",{{"object",id}});
    run("scene_camera",{{"position",{7,12,16}},{"target",{0,0,0}}});
    check(userSelection==SceneProperties::Instance()->GetSelectedGO() &&
        CameraProperties::Instance()->editorCamera.frustum.pos.Equals(position),"Ember changed selection or camera");
    run("create_folder",{{"path","Assets/Tests"}});
    auto file = "Assets/Tests/Probe.cs";
    run("create_script",{{"path",file}});
    auto doc = run("read_code",{{"path",file}});
    run("edit_code",{{"path",file},{"revision",doc.at("revision")},
                     {"text","using Lightsteam; public class Probe : Behaviour { "
                             "public override void Update() { transform.Rotate(Vector3.Up * 5); } }"}});
    auto save = command("save_code",{{"path",file}});
    check(!commands.review(save).empty(), "Missing script save confirmation");
    commands.execute(save);
    auto& project = Authoring::project();
    check(!project.busy(),"Ember save triggered live compilation");
    Authoring::Project reopened;
    check(reopened.refresh().ok && reopened.awaitingPublication,"Lost pending Ember script state on reopen");
    check(project.compile(false).ok && !project.awaitingPublication,"Manual compilation failed");
    run("attach_script",{{"object",id},{"type","Probe"}});
    auto deletion=command("delete_asset",{{"path",file}});
    deletion.actor=91;
    check(commands.review(deletion).contains("Ember probe / Script"),"Script deletion omitted affected object");
    bool refused=false;
    try { commands.execute(deletion); } catch (const std::exception&) { refused=true; }
    check(refused && std::filesystem::exists(file),"Unapproved deletion changed disk");
    commands.execute(command("play",J::object()));
    run("pause",J::object());
    commands.execute(command("tick",J::object()));
    auto* instance = Scripts::find(SceneProperties::Instance()->root,id);
    auto* transform = instance ? instance->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
    check(transform && transform->rotation.y > 49.f, "Script did not rotate the test object");
    auto simulate=[&](std::string action,Ember::Json args) {
        auto step=command(action,args);
        step.actor=91;
        step.state=Ember::Step::Approved;
        J result;
        auto until=SDL_GetTicks()+70000;
        while (!commands.prepare(91,step) || !commands.background(91,step,result)) {
            if (SDL_GetTicks()>until) throw std::runtime_error("Worker check timeout.");
            SDL_Delay(10);
        }
        return result;
    };
    check(!editor.ai->automaticCompilation(),"Expected optional background compilation");
    auto saved=GameFiles::read(file);
    auto pending=command("save_code",{{"path",file}});
    check(commands.prepare(91,pending),"Unexpected script wait");
    check(project.edit(file,project.buffers().at(file).revision,
        "using Lightsteam; public class Probe : Behaviour { public override void Update() { "
        "if(Input.GetKeyDown(Key.W) && Input.GetMouseButtonDown(MouseButton.Left)) Debug.Log(\"Private input\"); } }").ok,
        "Could not prepare unsaved script");
    bool stale=false;
    try { commands.prepare(91,pending); } catch (const std::runtime_error&) { stale=true; }
    check(stale,"Stale save approval was accepted");
    auto checkPlay=simulate("play",{{"frames",3},{"input",{{"key",{{"26",1}}},{"mouse",{{"1",1}}}}}});
    check(checkPlay.at("frame")==3 && checkPlay.at("isolated") && checkPlay.at("messages").size()==1 &&
        checkPlay.at("messages").dump().contains("Private input") && saved==GameFiles::read(file),"Isolated input or buffer simulation failed");
    check(simulate("pause",J::object()).at("paused") && simulate("tick",J::object()).at("frame")==4,"Isolated tick failed");
    simulate("stop",J::object());
    check(app.scene->Playing() && transform->rotation.y>49.f && transform->rotation.y<51.f,"Worker modified live Play");
    puts("Verified isolated compilation and independent Play while the live session was paused");
    run("stop",J::object());
    check(project.reload(file,project.buffers().at(file).revision).ok,"Unable to restore the saved script");
    const auto assembly=project.assembly();
    check(editor.ai->setAutomaticCompilation(true).empty(),"Unable to turn on isolated compilation");
    auto automatic=simulate("save_code",{{"path",file}});
    check(automatic.at("saved") && project.assembly()==assembly && project.awaitingPublication &&
        editor.ai->setAutomaticCompilation(false).empty(),"Automatic compilation replaced the live assembly");
    check(project.compile(false).ok,"Unable to publish approved script");
    const auto package=simulate("build",J::object());
    check(std::filesystem::exists(Projects::fromUtf8(package.at("executable").get<std::string>())),"No background build output");
    puts("Verified stale save rejection, private inputs, automatic checks, live publication and background export");
    check(!editor.PanelByTitle("Code Editor")->enabled, "Script editing opened a hidden window");
    check(!editor.PanelByTitle("Hierarchy")->enabled, "Scene editing opened a hidden window");
    check(!command("delete_object",{{"object",id}}).approval.empty(), "Missing delete confirmation");
    check(!run("configuration",J::object()).contains("permissions"), "Exposed Ember settings");
    bool denied = false;
    try { run("configuration",{{"permissions",true}}); } catch (const std::exception&) { denied = true; }
    check(denied, "An editor action changed Ember access");
    denied = false;
    try { run("read_code",{{"path","Assets/../Project/Test.cs"}}); } catch (const std::exception&) { denied = true; }
    check(denied, "An editor action accepted a non-asset path");
    auto& chats=editor.ember->chats;
    namespace fs=std::filesystem;
    check(fs::exists("AGENTS.md"),"Missing project instructions file");
    auto defaults=GameFiles::binaries()/"Resources/Defaults/skills";
    check(Ember::inspectSkill(defaults/"grilling").title=="Grilling" &&
        Ember::inspectSkill(defaults/"karpathy-guidelines").name=="karpathy-guidelines","Default skills or metadata missing");
    auto original=fs::absolute("Original");
    fs::create_directories(original/"Assets");
    fs::create_directories(original/"Project");
    fs::create_directories(original/"Ember's Vault");
    Projects::writeManifest(original,"Original");
    GameFiles::write(original/"AGENTS.md","Use $grilling");
    GameFiles::write(original/"Ember's Vault"/"marker.txt","test");
    auto included=Projects::duplicate(original,fs::absolute("Include"),"Include");
    auto excluded=Projects::duplicate(original,fs::absolute("Exclude"),"Exclude",false);
    check(GameFiles::read(included/"AGENTS.md")=="Use $grilling" && GameFiles::read(excluded/"AGENTS.md")=="Use $grilling",
        "Missing instructions in project copy");
    check(GameFiles::read(included/"Ember's Vault"/"marker.txt")=="test" &&
        !fs::exists(excluded/"Ember's Vault"/"marker.txt"),"Project Vault duplication option failed.");
    auto& vault=chats.vault;
    check(vault.enabled(),"Vault failed to open.");
    auto& invalid=vault.store("Bad.png","invalid image");
    try { chats.transfer(invalid.id,"Assets/Bad.png"); } catch (const std::exception&) {}
    check(std::filesystem::exists(vault.path(invalid)) && !std::filesystem::exists("Assets/Bad.png"),
        "Failed import lost a file.");
    vault.erase(invalid.id);
    auto& shader=vault.store("Broken.shader","invalid shader");
    try { chats.transfer(shader.id,"Assets/Tests/Broken.shader"); } catch (const std::exception&) {}
    check(fs::exists(vault.path(shader)) && !fs::exists("Assets/Tests/Broken.shader") &&
        !fs::exists("Assets/Tests/Broken.shader.meta"),"Failed shader import was not rolled back.");
    vault.erase(shader.id);
    auto& script=vault.store("FromChat.cs","// Script from Ember");
    auto previous=vault.path(script);
    auto authored=GameFiles::read(file);
    try { chats.transfer(script.id,file); } catch (const std::exception&) {}
    check(fs::exists(previous) && GameFiles::read(file)==authored,"Import replaced an existing file.");
    chats.transfer(script.id,"Assets/Tests/FromChat.cs");
    check(!std::filesystem::exists(previous) && script.asset==project.buffers().at("Assets/Tests/FromChat.cs").id,
        "Script was not moved into the Library.");
    auto moved=project.relocate("Assets/Tests/FromChat.cs",project.buffers().at("Assets/Tests/FromChat.cs").revision,"Assets/Tests/Renamed.cs");
    check(moved.ok && vault.path(script)=="Assets/Tests/Renamed.cs","Chat link did not follow Library rename.");
    auto& ref=vault.attach("Assets/Tests/Renamed.cs");
    check(ref.id==script.id && ref.name=="Renamed.cs" &&
        ref.needs()==(Ember::Access::Library|Ember::Access::Code),"Library reference lost name or permissions.");
    Ember::Picture image{4,4,std::vector<unsigned char>(64,255)};
    auto& picture=vault.store("Preview.png",image.png());
    previous=vault.path(picture);
    chats.transfer(picture.id,"Assets/Tests/Preview.png");
    check(!std::filesystem::exists(previous) && vault.path(picture)=="Assets/Tests/Preview.png","Texture transfer failed.");
    const std::string notes = "Assets/Tests/Design.MD";
    const std::string body = "# Plan\n- [x] *Done*\n[Link](https://example.org)\n"
        "| A | B |\n| --- | --- |\n| Left | Right |\n![Image](Preview.png)";
    auto& note = vault.store("Design.MD", "# Draft");
    chats.transfer(note.id, notes);
    check(vault.path(note) == notes && fs::exists(notes + ".meta"), "Markdown Vault transfer failed");
    auto draft = run("read_code", {{"path",notes}});
    auto change = command("edit_code", {{"path",notes},{"revision",draft.at("revision")},{"text",body}});
    commands.execute(change);
    check(!commands.review(change).empty() && GameFiles::read(notes) == "# Draft", "Missing dirty document review");
    auto persist = command("save_code", {{"path",notes}});
    check(!commands.review(persist).empty(), "Missing Markdown save approval");
    commands.execute(persist);
    check(GameFiles::read(notes) == body, "Markdown save failed");
    const std::string movedNote = "Assets/Tests/Plan.MD";
    commands.execute(command("move_asset", {{"path",notes},{"to",movedNote}}));
    check(vault.path(note) == movedNote && run("read_code",{{"path",movedNote}}).at("text") == body,
        "Markdown move lost its link or contents");
    auto create = command("create_markdown", {{"path","Assets/Tests/Blank.markdown"}});
    check(!create.approval.empty(), "Missing Markdown create approval");
    commands.execute(create);
    check(fs::file_size("Assets/Tests/Blank.markdown") == 0, "Empty document creation failed");
    GameFiles::write("External.Markdown", "external");
    commands.execute(command("import_asset", {{"source",Projects::utf8(fs::absolute("External.Markdown"))},
        {"path","Assets/Tests/External.markdown"}}));
    check(GameFiles::read("Assets/Tests/External.markdown") == "external", "Markdown import failed");
    auto* destination = FileSystemProperties::Instance()->currentFolder;
    const auto dropped = destination->path + "/Dropped.MD";
    GameFiles::write("Dropped.MD", "");
    app.fileSystem->DragAndDrop(Projects::utf8(fs::absolute("Dropped.MD")));
    GameFiles::write("Dropped.MD", "replacement");
    app.fileSystem->DragAndDrop(Projects::utf8(fs::absolute("Dropped.MD")));
    check(fs::file_size(dropped) == 0, "Markdown drop failed or overwrote an existing document");
    printf("Markdown import, approval, editing, saving and rename passed\n");
    const std::string plain = "Assets/Tests/Draft.TXT";
    const std::string literal = "# Heading\n**literal** [link](https://example.org)\n- [ ] task";
    auto& txt = vault.store("Draft.TXT", literal);
    chats.transfer(txt.id, plain);
    check(txt.needs() == (Ember::Access::Library | Ember::Access::Code) && fs::exists(plain+".meta"),
        "TXT Vault transfer lost metadata or permissions");
    auto originalText = run("read_code", {{"path",plain}});
    check(originalText.at("text") == literal, "TXT changed on import");
    auto editText = command("edit_code", {{"path",plain},{"revision",originalText.at("revision")},{"text",literal+"!"}});
    commands.execute(editText);
    auto saveText = command("save_code", {{"path",plain}});
    check(!commands.review(editText).empty() && !commands.review(saveText).empty(), "Missing TXT review");
    commands.execute(saveText);
    const std::string renamed = "Assets/Tests/Notes.TXT";
    commands.execute(command("move_asset", {{"path",plain},{"to",renamed}}));
    check(vault.path(txt) == renamed && GameFiles::read(renamed) == literal+"!", "TXT save or move failed");
    auto newText = command("create_text", {{"path","Assets/Tests/Blank.txt"}});
    check(!newText.approval.empty(), "Missing text creation approval");
    commands.execute(newText);
    check(fs::file_size("Assets/Tests/Blank.txt") == 0, "New text file was not empty");
    commands.execute(command("delete_asset", {{"path","Assets/Tests/Blank.txt"}}));
    check(!fs::exists("Assets/Tests/Blank.txt.meta"), "Deleted TXT left metadata behind");
    GameFiles::write("External.txt", literal);
    commands.execute(command("import_asset", {{"source",Projects::utf8(fs::absolute("External.txt"))},
        {"path","Assets/Tests/Imported.txt"}}));
    app.fileSystem->DragAndDrop(Projects::utf8(fs::absolute("External.txt")));
    check(GameFiles::read("Assets/Tests/Imported.txt") == literal &&
        GameFiles::read(destination->path + "/External.txt") == literal, "TXT external import failed");
    printf("TXT imports, permissions, literal text, create, edit, save, rename and delete passed\n");
    const std::string jsonPath = "Assets/Tests/Settings.JSON";
    auto& jsonFile = vault.store("Settings.JSON", "{\"unfinished\":");
    chats.transfer(jsonFile.id, jsonPath);
    auto invalidJson = run("read_code", {{"path",jsonPath}});
    check(!invalidJson.at("valid").get<bool>() && invalidJson.at("error").get<std::string>().contains("column"),
        "JSON import did not expose a syntax error");
    auto editJson = [&](const J& doc, const std::string& text) {
        return run("edit_code", {{"path",jsonPath},{"revision",doc.at("revision")},{"text",text}});
    };
    check(editJson(invalidJson, "[1,]").at("valid") == false, "Ember accepted a trailing comma");
    auto saveJson = command("save_code", {{"path",jsonPath}});
    saveJson.approval = commands.review(saveJson);
    check(saveJson.approval.contains("Invalid JSON"), "Missing invalid JSON warning");
    bool blocked = false;
    try { commands.execute(saveJson); } catch (const std::exception&) { blocked = true; }
    check(blocked && GameFiles::read(jsonPath) == "{\"unfinished\":", "Unapproved invalid save reached disk");
    saveJson.state = Ember::Step::Approved;
    commands.execute(saveJson);
    check(GameFiles::read(jsonPath) == "[1,]", "Approved JSON draft did not save");
    check(editJson(run("read_code", {{"path",jsonPath}}), "[1]").at("valid") == true, "JSON repair failed");
    saveJson.approval = commands.review(saveJson);
    commands.execute(saveJson);
    const std::string target = "Assets/Tests/Options.JSON";
    commands.execute(command("move_asset", {{"path",jsonPath},{"to",target}}));
    check(vault.path(jsonFile) == target && GameFiles::read(target) == "[1]", "JSON link or repair lost on move");
    auto createJson = command("create_json", {{"path","Assets/Tests/New.json"}});
    createJson.approval = commands.review(createJson);
    createJson.state = Ember::Step::Approved;
    commands.execute(createJson);
    check(J::parse(GameFiles::read("Assets/Tests/New.json")) == J::object(), "Missing default JSON object");
    GameFiles::write("External.json", "false");
    commands.execute(command("import_asset", {{"source",Projects::utf8(fs::absolute("External.json"))},
        {"path","Assets/Tests/Imported.json"}}));
    app.fileSystem->DragAndDrop(Projects::utf8(fs::absolute("External.json")));
    check(GameFiles::read("Assets/Tests/Imported.json") == "false" &&
        GameFiles::read(destination->path + "/External.json") == "false", "JSON external import failed");
    printf("JSON import, validation, approval, repair, move and creation passed\n");
    if (std::filesystem::exists("cube.fbx")) {
        auto& cube=vault.attach("cube.fbx");
        auto preview=Ember::MeshPreview(vault.path(cube)).render(120);
        check(!preview.png().empty() && !std::filesystem::exists("Assets/cube.fbx"),"Vault model registered without import.");
        previous=vault.path(cube);
        chats.transfer(cube.id,"Assets/Tests/FromVault.fbx");
        check(!fs::exists(previous) && vault.path(cube)=="Assets/Tests/FromVault.fbx","FBX transfer failed.");
    }
    auto& turn=chats.current().turns.emplace_back();
    turn.messages={"Sample","Generated test files"};
    chats.deliver(chats.current(),turn,"example.txt","Example");
    chats.deliver(chats.current(),turn,"image.png",image.png());
    editor.ember->enabled=true;
    editor.ember->browser.visible=true;
    printf("Ember Vault imports, failure preservation, Library references and previews passed\n");
    printf("Ember window, scene, asset, script and permission checks passed\n");
    check(ImGui::GetCurrentContext()->GetLabelIcon("Docs") != ImTextureID_Invalid, "Missing Docs icon");
    auto& manual = editor.docs->manual;
    check(editor.ember->chats.manual == &manual && !editor.docs->enabled, "Manual must work while hidden");
    auto hits = manual.search("Input.GetKeyDown");
    check(!hits.empty() && hits.front().target=="API/Input.md#getkeydown", "Wrong API search result");
    check(manual.resolve("Editor/Game.md","../API/Input.md#getkeydown")==hits.front().target,
        "Broken Docs link");
    check(manual.help("Code Editor","GetKeyDown")==hits.front().target &&
        manual.help("Inspector")=="Editor/Inspector.md", "Context help failed");
    std::vector<std::string> sources;
    auto context = manual.context("How do I use Input.GetKeyDown?",sources,true);
    check(context.contains("GetKeyDown(Key key)") && context.size()<3400 && sources.size()<=3,
        "Missing or excessive Docs context");
    check(manual.help("Code Editor","Lightsteam.Texture.Find(string)")=="API/Texture.md#find",
        "Ambiguous C# method resolved to the wrong class");
    ImGui::SetWindowFocus("Inspector");
    ImGui::GetIO().AddKeyEvent(ImGuiKey_F1,true);
}
