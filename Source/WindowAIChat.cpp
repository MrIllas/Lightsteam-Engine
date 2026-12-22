#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowAIChat.h"
#include "Docs.h"
#include "EditorTheme.h"
#include "EmberSettings.h"
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <format>
#include <utility>

namespace
{
    enum class Icon { Sidebar, More, Bottom };

    bool iconButton(const char* id, Icon kind, const char* tooltip)
    {
        const float side = ImGui::GetFrameHeight();
        const auto p = ImGui::GetCursorScreenPos();
        const auto center = p + ImVec2(side, side) * .5f;
        const float r = side * .28f;
        const bool clicked = ImGui::InvisibleButton(id, {side, side}, ImGuiButtonFlags_EnableNav);
        const bool hover = ImGui::IsItemHovered();
        auto* draw = ImGui::GetWindowDrawList();
        if (hover || kind == Icon::Bottom)
            draw->AddRectFilled(p, p + ImVec2(side, side), ImGui::GetColorU32(
                hover ? ImGuiCol_ButtonHovered : ImGuiCol_Button), kind == Icon::Bottom ? side : 5.f);
        const auto color = ImGui::GetColorU32(hover ? ImGuiCol_Text : ImGuiCol_TextDisabled);
        const auto a = center - ImVec2(r, r), b = center + ImVec2(r, r);
        if (kind == Icon::Sidebar) {
            draw->AddRect(a, b, color, 2.f);
            draw->AddLine({center.x - r * .3f, a.y}, {center.x - r * .3f, b.y}, color);
        } else if (kind == Icon::More) {
            for (int i = -1; i <= 1; ++i) draw->AddCircleFilled(center + ImVec2(r * .85f * i, 0), 1.4f, color);
        } else if (kind == Icon::Bottom) {
            ImGui::RenderArrow(draw, center - ImVec2(1,1) * (ImGui::GetFontSize() * .5f), color, ImGuiDir_Down);
        }
        ImGui::SetItemTooltip("%s", tooltip);
        return clicked;
    }

    void ellipsis(const std::string& value, ImVec2 pos, float width, ImGuiCol color)
    {
        if (width <= 0) return;
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(color));
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, pos + ImVec2(width, ImGui::GetFontSize()),
            pos.x + width, value.data(), value.data() + value.size(), nullptr);
        ImGui::PopStyleColor();
    }

    void activity(const Ember::Conversation& chat, ImVec2 pos, float size)
    {
        const auto texture = ImGui::GetCurrentContext()->GetLabelIcon("Ember.Activity");
        auto* draw = ImGui::GetWindowDrawList();
        if (!texture) {
            draw->AddCircleFilled(pos + ImVec2(size,size)*.5f, size*.16f, ImGui::GetColorU32(ImGuiCol_TextLink));
            return;
        }
        const int frame = chat.waiting() ? 8 + int(ImGui::GetTime()*3)%4 :
            chat.busy() ? int(ImGui::GetTime()*12)%8 : 8;
        pos = ImTrunc(pos);
        draw->AddImage(texture,pos,pos+ImVec2(size,size),{frame/12.f,0},{(frame+1)/12.f,1});
        if (ImGui::IsMouseHoveringRect(pos,pos+ImVec2(size,size))) {
            const char* status = chat.waiting() ? "Waiting for you" :
                chat.busy() && chat.turns.back().queuedForEditor ? "Waiting for editor" : chat.busy() ? "Working" : "Paused";
            if (chat.task) ImGui::SetTooltip("%s   %zu/%zu\n%s",status,chat.task->done(),chat.task->items.size(),chat.task->title.c_str());
            else ImGui::SetTooltip("%s",status);
        }
    }

    void objectives(const Ember::Checklist& task)
    {
        const float em = ImGui::GetFontSize();
        auto* draw = ImGui::GetWindowDrawList();
        for (auto& item : task.items) {
            const auto start = ImGui::GetCursorScreenPos();
            const auto center = start + ImVec2(.56f*em,.5f*em);
            auto ink = ImGui::GetColorU32(ImGuiCol_TextDisabled);
            if (item.status == "done") {
                ink = ImGui::GetColorU32(EditorTheme::Success);
                auto corner = center + ImVec2(-.07f,.2f)*em;
                draw->AddLine(center-ImVec2(.32f,.03f)*em,corner,ink,2);
                draw->AddLine(corner,center+ImVec2(.33f,-.24f)*em,ink,2);
            } else if (item.status == "blocked") {
                ink = ImGui::GetColorU32(EditorTheme::Warning);
                draw->AddCircle(center,em*.33f,ink,0,1.5f);
                draw->AddLine(center-ImVec2(.17f,0)*em,center+ImVec2(.17f,0)*em,ink,1.5f);
            } else {
                if (item.status == "working") {
                    ink = ImGui::GetColorU32(ImGuiCol_TextLink);
                    draw->AddCircleFilled(center,em*.16f,ink);
                }
                draw->AddCircle(center,em*.31f,ink,0,1.5f);
            }
            ImGui::Indent(em*1.35f);
            if (item.status == "done") ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s",item.label.c_str());
            if (item.status == "done") ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(22*em);
                ImGui::TextUnformatted(item.status.c_str());
                if (!item.evidence.empty()) ImGui::TextUnformatted(item.evidence.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            ImGui::Unindent(em*1.35f);
        }
    }

    float checklistHeight(const Ember::Conversation& chat, float available)
    {
        if (!chat.task) return 0;
        auto& task = *chat.task;
        const float row = ImGui::GetFrameHeightWithSpacing();
        float base = row + 7.f + ImGui::GetStyle().ItemSpacing.y;
        if (!chat.busy()) base += row;
        float items = task.collapsed ? 0.f : ImMin(6.f,float(task.items.size()))*ImGui::GetTextLineHeightWithSpacing();
        return ImMin(base + items,ImMax(row,available*.55f));
    }

    void checklist(Ember::Chats& chats, float height, int limit)
    {
        auto& chat = chats.current();
        auto& task = *chat.task;
        const bool controls = !chat.busy();
        const bool queued = !task.queued.empty() || !task.queuedFiles.empty();
        const float em = ImGui::GetFontSize();
        if (ImGui::BeginChild("##checklist",{0,height})) {
            auto pos = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x, row = ImGui::GetFrameHeight();
            if (ImGui::InvisibleButton("##fold",{width,row},ImGuiButtonFlags_EnableNav)) task.collapsed = !task.collapsed;
            auto* draw = ImGui::GetWindowDrawList();
            if (ImGui::IsItemHovered()) {
                draw->AddRectFilled(pos,pos+ImVec2(width,row),ImGui::GetColorU32(ImGuiCol_HeaderHovered),4);
                ImGui::SetTooltip("%s\n%s\n%s",task.title.c_str(),task.totals().c_str(),
                    queued ? "Message queued" : task.reason.c_str());
            }
            pos.y += (row-em)/2;
            auto accent = ImGui::GetColorU32(ImGuiCol_TextLink);
            ImGui::RenderArrow(draw,pos,accent,task.collapsed ? ImGuiDir_Right : ImGuiDir_Down);
            auto count = std::format("{}/{}  |  {}/{}{}",task.done(),task.items.size(),task.runRequests,limit,
                width > 23*em ? " requests" : " req");
            const auto x = pos.x+width-ImGui::CalcTextSize(count.c_str()).x;
            ellipsis(queued ? "Message queued" : task.title,pos+ImVec2(em*1.2f,0),x-pos.x-em*1.7f,ImGuiCol_Text);
            draw->AddText({x,pos.y},accent,count.c_str());
            const auto bar = ImGui::GetCursorScreenPos();
            draw->AddRectFilled(bar,bar+ImVec2(width,3),ImGui::GetColorU32(ImGuiCol_FrameBg),2);
            if (task.done()) draw->AddRectFilled(bar,bar+ImVec2(width*float(task.done())/task.items.size(),3),accent,2);
            ImGui::Dummy({0,3});
            if (controls) {
                if (!chat.turns.back().plan.blocked && task.state != Ember::Checklist::Waiting) {
                    ImGui::BeginDisabled(chats.unavailable()!=nullptr);
                    if (task.redirect && chats.editor.scene) {
                        if (ImGui::SmallButton("Use this scene")) {
                            std::tie(task.generation,task.scenePath) = chats.editor.scene();
                            task.redirect = false;
                            task.queued += "\nThe user redirected this task to the current scene. Inspect it again before editing.";
                            chats.resume();
                        }
                        ImGui::SameLine();
                    }
                    if (ImGui::SmallButton("Resume")) chats.resume();
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                }
                if (task.state==Ember::Checklist::Waiting || chat.turns.back().plan.blocked) {
                    if (ImGui::SmallButton("Pause")) {
                        if (chat.turns.back().plan.blocked) chats.dismiss();
                        task.setState(Ember::Checklist::Paused,"Paused");
                        if (chats.vault.enabled()) chats.saveVault();
                    }
                    ImGui::SameLine();
                }
                if (ImGui::SmallButton("Cancel task")) {
                    chats.cancelTask();
                    ImGui::EndChild();
                    return;
                }
                ImGui::SameLine();
                ImGui::TextDisabled("%s",task.reason.c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s",task.reason.c_str());
            }
            if (!task.collapsed && ImGui::GetContentRegionAvail().y > 1) {
                if (ImGui::BeginChild("##objectives")) objectives(task);
                ImGui::EndChild();
            }
        }
        ImGui::EndChild();
    }

    using Step = Ember::Step;

    std::string actionName(const Step& step)
    {
        if (step.action=="publish_scripts") return "compile and load scripts into the editor";
        auto name=step.action;
        std::replace(name.begin(),name.end(),'_',' ');
        if ((step.action=="screenshot" || step.action=="show_screenshot") &&
            step.args.contains("window") && step.args.at("window").is_string())
            name+=" "+step.args.at("window").get<std::string>();
        return name;
    }

    std::string liveAction(const Step& step)
    {
        auto& op=step.action;
        if (op=="compile") return "Checking compilation";
        if (op=="publish_scripts") return "Compiling and loading scripts into the editor";
        if (op=="search_docs" || op=="code_api") return "Looking up the API";
        if (op=="investigate") return "Researching with subagents";
        if (op=="logs" || op=="diagnostics") return "Checking diagnostics";
        if (op=="play" || op=="resume" || op=="tick" || op=="game_state") return "Testing the game";
        if ((op=="screenshot" || op=="show_screenshot") && step.args.contains("window") && step.args.at("window").is_string())
            return "Inspecting "+step.args.at("window").get<std::string>();
        if (op=="read_code" || op=="save_code" || op=="edit_code") {
            std::string verb=op=="read_code" ? "Reading " : op=="save_code" ? "Saving " : "Editing ";
            return verb+(step.args.contains("path") && step.args.at("path").is_string() ? step.args.at("path").get<std::string>() : "code");
        }
        return "Working  ·  "+actionName(step);
    }

    std::string_view category(const Step& step)
    {
        auto& op=step.action;
        if (op=="read_code" || op=="code_api" || op=="search_docs" || op=="code_list" ||
            op=="read_attachment" || op=="skill_file" || op=="load_skill") return "Files and APIs";
        if (op=="hierarchy" || op=="inspect" || op=="assets" || op=="about") return "Project inspection";
        if (op=="save_code" || op=="edit_code" || op=="create_script" || op=="create_shader" ||
            op=="create_markdown" || op=="create_json" || op=="create_text") return "File edits";
        if (op=="compile" || op=="diagnostics" || op=="publish_scripts") return "Compilation";
        if (op=="play" || op=="resume" || op=="tick" || op=="stop" || op=="pause" ||
            op=="game_state" || op=="logs") return "Game checks";
        if (op=="screenshot" || op=="show_screenshot") return "Screenshots";
        if (op=="investigate") return "Research";
        if (op=="deliver_file" || op=="generate_image") return "Generated files";
        return "Editor actions";
    }

    void drawStep(const Ember::Turn& turn,size_t i,bool active,bool& toggled)
    {
        auto& step=turn.plan.steps[i];
        const char* status=step.state==Step::Done?"Done":step.state==Step::Failed?"Failed":
            step.state==Step::Skipped?"Skipped":step.state==Step::Waiting?"Approval":
            active && turn.queuedForEditor?"Queued":active?"Running":"Pending";
        ImGui::PushID(int(i));
        const bool open=ImGui::TreeNodeEx("step",ImGuiTreeNodeFlags_SpanAvailWidth,"%s   %s",status,actionName(step).c_str());
        toggled |= ImGui::IsItemToggledOpen();
        if (open) {
            if (!step.objective.empty()) ImGui::TextWrapped("Objective   %s",step.objective.c_str());
            if (!step.decision.empty()) ImGui::TextDisabled("%s",step.decision.c_str());
            if (step.action=="deliver_file" && step.args.contains("name"))
                ImGui::TextWrapped("%s",step.args.at("name").dump().c_str());
            else if (!step.args.empty()) ImGui::TextWrapped("%s",step.args.dump(2).c_str());
            if (!step.result.empty()) ImGui::TextWrapped("%s",step.result.c_str());
            if (step.action=="investigate") for (auto& child:turn.research) {
                if (child.step!=i) continue;
                ImGui::PushID(&child);
                auto seconds=child.job?std::chrono::duration<double>(std::chrono::steady_clock::now()-child.started).count():child.elapsedMs/1000.;
                if (ImGui::TreeNode("research","Subagent   %s   %.1fs   %s tokens",child.status.c_str(),seconds,Ember::tokenCount(child.tokens).c_str())) {
                    ImGui::TextWrapped("%s",child.assignment.c_str());
                    if (!child.findings.empty()) ImGui::TextWrapped("%s",child.findings.c_str());
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }

    std::string groupTitle(const Ember::Turn& turn,size_t first,size_t end)
    {
        auto& steps=turn.plan.steps;
        auto name=category(steps[first]);
        size_t failed=0,skipped=0,agents=0;
        std::set<std::string> files;
        for (auto i=first;i<end;++i) {
            auto& step=steps[i];
            failed+=step.state==Step::Failed;
            skipped+=step.state==Step::Skipped;
            if (name=="File edits" && step.args.contains("path")) files.insert(step.args.at("path").dump());
        }
        std::string title(name);
        if (!failed && !skipped) {
            if (name=="Files and APIs") title="Explored files and APIs";
            if (name=="Project inspection") title="Inspected the project";
            if (name=="Compilation") title="Checked compilation";
            if (name=="Game checks") title="Checked gameplay and logs";
            if (name=="File edits" && !files.empty()) title=std::format("Edited {} file{}",files.size(),files.size()==1?"":"s");
            if (name=="Screenshots") {
                title="Inspected";
                std::set<std::string> seen;
                for (auto i=first;i<end;++i) {
                    auto& args=steps[i].args;
                    if (!args.contains("window") || !args.at("window").is_string()) continue;
                    auto window=args.at("window").get<std::string>();
                    if (seen.insert(window).second) title+=(seen.size()==1?" ":", ")+window;
                }
            }
            if (name=="Research") {
                for (auto& child:turn.research) if (child.step>=first && child.step<end) ++agents;
                title=std::format("Delegated to {} subagent{}",agents,agents==1?"":"s");
            }
        }
        if (end-first>1) title+=std::format("  ·  {} actions",end-first);
        if (failed) title+=std::format("  ·  {} failed",failed);
        if (skipped) title+=std::format("  ·  {} skipped",skipped);
        return title;
    }

    void drawActivity(const Ember::Turn& turn,Ember::Verbosity view,bool busy,bool& toggled)
    {
        auto& plan=turn.plan;
        auto& steps=plan.steps;
        if (steps.empty()) return;
        if (view==Ember::Verbosity::Detailed) {
            for (size_t i=0;i<steps.size();++i) drawStep(turn,i,busy && i==plan.next,toggled);
        } else if (view==Ember::Verbosity::Compact) {
            std::vector<size_t> groups;
            for (size_t i=0;i<plan.next;++i)
                if (!i || category(steps[i])!=category(steps[i-1])) groups.push_back(i);
            // Bound compact history even when edits, checks and captures alternate.
            const size_t older=groups.size()>4 ? groups.size()-4 : 0;
            bool showOlder=false;
            if (older) {
                showOlder=ImGui::TreeNodeEx("earlier",ImGuiTreeNodeFlags_SpanAvailWidth,"Earlier activity  ·  %zu actions",groups[older]);
                toggled |= ImGui::IsItemToggledOpen();
            }
            for (size_t g=showOlder?0:older;g<groups.size();++g) {
                if (showOlder && g==older) ImGui::TreePop();
                size_t first=groups[g],end=g+1<groups.size()?groups[g+1]:plan.next;
                ImGui::PushID(int(first));
                bool open=ImGui::TreeNodeEx("group",ImGuiTreeNodeFlags_SpanAvailWidth,"%s",groupTitle(turn,first,end).c_str());
                toggled |= ImGui::IsItemToggledOpen();
                if (open) {
                    for (size_t i=first;i<end;++i) drawStep(turn,i,false,toggled);
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
        }
        if (view==Ember::Verbosity::Detailed || (turn.archived && turn.archived->state==Ember::Checklist::Complete)) return;
        for (size_t i=0;i<plan.next;++i) {
            auto& step=steps[i];
            if (step.state!=Step::Failed) continue;
            const auto retry=[&](const Step& later) {
                if (later.state!=Step::Done || step.action!=later.action) return false;
                for (auto key:{"path","object","instance","window","id"})
                    if (step.args.contains(key) && (!later.args.contains(key) || step.args.at(key)!=later.args.at(key))) return false;
                return true;
            };
            if (std::any_of(steps.begin()+i+1,steps.end(),retry)) continue;
            ImGui::PushID(int(i));
            ImGui::PushStyleColor(ImGuiCol_Text,EditorTheme::Warning);
            auto open=ImGui::TreeNode("issue","%s   %s",step.decision=="Denied"?"Denied":"Failed",actionName(step).c_str());
            ImGui::PopStyleColor();
            toggled |= ImGui::IsItemToggledOpen();
            if (open) {
                ImGui::TextWrapped("%s",step.result.c_str());
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
    }

    bool matches(const Ember::Conversation& chat, const std::string& search)
    {
        auto contains = [&](const char* text) { return ImStristr(text, nullptr, search.c_str(), nullptr) != nullptr; };
        return search.empty() || contains(chat.label()) || std::ranges::any_of(chat.turns, [&](const auto& turn) {
            return contains(turn.messages.user.c_str()) || contains(turn.messages.assistant.c_str());
        });
    }
}

int WindowAIChat::Working() const
{
    return int(std::ranges::count_if(chats.all(), [this](const auto& chat) {
        return chat.busy() || (ai.enabled() && chat.matches(ai.active()) && chat.waiting());
    }));
}

void WindowAIChat::Poll()
{
    std::vector<int> running;
    for (auto& chat : chats.all()) if (chat.busy()) running.push_back(chat.id);
    chats.sync();
    auto* nav = ImGui::GetCurrentContext()->NavWindow;
    bool focused = enabled && nav && nav->RootWindow == ImGui::FindWindowByName(Title) &&
        !ImGui::GetIO().AppFocusLost;
    for (int id : running) {
        auto* chat = chats.find(id);
        if (!chat || chat->busy()) continue;
        if (chats.editor.cancelWork) chats.editor.cancelWork(id);
        if (focused || chat->waiting() || chat->task || !chat->turns.back().error.empty()) continue;
        notice = std::string("Ember finished  ") + chat->label();
        noticeUntil = ImGui::GetTime()+4;
    }
}

void WindowAIChat::Toolbar(float side)
{
    const int count = Working();
    const auto text = std::to_string(count);
    const float width = side + ImGui::CalcTextSize(text.c_str()).x + 8;
    const auto last = ImGui::GetItemRectMax();
    const float end = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 10;
    auto* draw = ImGui::GetWindowDrawList();
    if (noticeUntil > ImGui::GetTime()) {
        const float space = end - last.x - (count ? width : 0) - 16;
        if (space > 60) ellipsis(notice,{last.x+8,last.y-ImGui::GetFontSize()},space,ImGuiCol_TextDisabled);
    }
    if (!count) return;
    const Ember::Conversation* urgent = nullptr;
    for (auto& chat : chats.all()) if (chat.matches(ai.active()) && (chat.busy() || chat.waiting())) {
        if (!urgent || chat.waiting()) urgent = &chat;
        if (chat.waiting()) break;
    }
    if (!urgent) return;
    ImGui::SameLine();
    auto pos = ImGui::GetCursorScreenPos();
    pos.x = end - width;
    ImGui::SetCursorScreenPos(pos);
    if (ImGui::InvisibleButton("##EmberWork",{width,side})) {
        enabled = true;
        browser.visible = false;
        chats.select(urgent->id);
        focus = true;
        ImGui::SetWindowFocus(Title);
    }
    activity(*urgent,pos,side);
    draw->AddText(pos+ImVec2(side+4,(side-ImGui::GetFontSize())/2),ImGui::GetColorU32(ImGuiCol_Text),text.c_str());
    if (ImGui::IsItemHovered() && ImGui::BeginTooltip()) {
        for (auto& c : chats.all()) if (c.matches(ai.active()) && (c.busy() || c.waiting())) {
            auto& plan = c.turns.back().plan;
            const auto detail = plan.pending() ? plan.steps[plan.next].waitingFor : std::string{};
            ImGui::Text("%s  %s",c.label(),c.waiting() ? "Waiting for you" : detail.empty() ? "Working" : detail.c_str());
            if (c.task) ImGui::TextDisabled("%zu/%zu  %s",c.task->done(),c.task->items.size(),c.task->title.c_str());
        }
        ImGui::EndTooltip();
    }
}

WindowAIChat::WindowAIChat(ModuleAI& module, std::function<void()> openConfiguration)
    : ai(module), chats(module), configure(std::move(openConfiguration))
{
    name = Title;
}

void WindowAIChat::Start()
{
    // Keep the editor's default font at index zero. These fonts are scoped to the chat.
    auto* atlas = ImGui::GetIO().Fonts;
    if (atlas->Fonts.empty()) atlas->AddFontDefault();
    wchar_t windows[MAX_PATH]{};
    if (!GetWindowsDirectoryW(windows, MAX_PATH)) return;
    auto load = [&](const char* name) {
        const auto path = (std::filesystem::path(windows) / "Fonts" / name).u8string();
        ImFontConfig config;
        config.Flags |= ImFontFlags_NoLoadError;
        return atlas->AddFontFromFileTTF(reinterpret_cast<const char*>(path.c_str()), 16, &config);
    };
    chatFont = load("segoeui.ttf");
    transcript.codeFont = load("consola.ttf");
}

void WindowAIChat::NewChat()
{
    browser.visible=false;
    chats.create();
    search.clear();
    focus = true;
}

void WindowAIChat::DrawOptions()
{
    if (ImGui::MenuItem("New chat")) NewChat();
    if (ImGui::BeginMenu("Conversation view")) {
        constexpr const char* names[]={"Conversation","Compact","Detailed"};
        for (int i=0;i<3;++i)
            if (ImGui::MenuItem(names[i],nullptr,int(ai.verbosity())==i))
                composer.error=ai.setVerbosity(Ember::Verbosity(i));
        ImGui::EndMenu();
    }
    if (chats.vault.enabled() && ImGui::MenuItem("Ember's Vault")) browser.visible=true;
    if (ImGui::MenuItem("Configure Ember")) configure();
}

void WindowAIChat::ChatMenu(int id)
{
    auto* chat = chats.find(id);
    if (!chat) return;
    if (ImGui::MenuItem(chat->pinned ? "Unpin" : "Pin")) chat->pinned = !chat->pinned;
    if (chats.vault.enabled() && !chat->busy() && ImGui::MenuItem("Continue with another model...")) browser.branch(id);
    if (ImGui::MenuItem("Rename")) {
        editing = id;
        rename = chat->label();
        pending = Dialog::Rename;
    }
    if (ImGui::MenuItem("Delete")) {
        editing = id;
        pending = Dialog::Delete;
    }
}

void WindowAIChat::DrawDialogs()
{
    if (pending != Dialog::None) {
        ImGui::OpenPopup(pending == Dialog::Rename ? "Rename chat" : "Delete chat?");
        pending = Dialog::None;
    }
    auto* chat = chats.find(editing);
    if (ImGui::BeginPopupModal("Rename chat", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##title", &rename, ImGuiInputTextFlags_EnterReturnsTrue);
        const bool valid = chat && rename.find_first_not_of(" \t\r\n") != rename.npos;
        ImGui::BeginDisabled(!valid);
        if ((ImGui::Button("Rename") || enter) && valid) {
            chat->title = rename;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopupModal("Delete chat?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("This removes the conversation and stops any reply.");
        if (ImGui::Button("Delete conversation")) {
            chats.remove(editing);
            ImGui::CloseCurrentPopup();
        }
        if (chats.vault.enabled()) {
            ImGui::TextDisabled("Shared files and Library assets are always kept.");
            if (ImGui::Button("Delete conversation and its files")) {
                chats.remove(editing,true);
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void WindowAIChat::DrawSidebar(bool popup)
{
    const float em = ImGui::GetFontSize();
    const float side = ImGui::GetFrameHeight();
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, em * .5f);
    if (ImGui::Button("+  New chat", {-1, side * 1.3f})) {
        NewChat();
        if (popup) ImGui::CloseCurrentPopup();
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
    ImGui::InputTextWithHint("##search", "Search chats", &search, ImGuiInputTextFlags_EscapeClearsAll);
    ImGui::PopStyleColor();

    int selected = 0;
    int wasUnpinned = 0;
    bool any = false;
    for (bool pinned : {true, false}) {
        bool heading = false;
        for (const auto& chat : chats.all()) {
            if (chat.id == wasUnpinned || chat.pinned != pinned || !chat.matches(ai.active()) || !matches(chat, search)) continue;
            if (!heading) {
                ImGui::Spacing();
                ImGui::TextDisabled("%s", pinned ? "Pinned" : "Chats");
                heading = any = true;
            }
            ImGui::PushID(chat.id);
            const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x - side);
            const auto start = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##chat", {width, side}, ImGuiButtonFlags_EnableNav)) selected = chat.id;
            const bool hovered = ImGui::IsItemHovered();
            if (hovered || chat.id == chats.current().id)
                ImGui::GetWindowDrawList()->AddRectFilled(start, start + ImVec2(width + side, side),
                    ImGui::GetColorU32(hovered ? ImGuiCol_HeaderHovered : ImGuiCol_Header), em * .45f);
            const float icon = chat.busy() || chat.task || chat.waiting() ? ImTrunc(ImMin(side,1.5f*em)) : 0;
            ellipsis(chat.label(), start + ImVec2(.45f * em, (side - em) / 2), width - em - icon, ImGuiCol_Text);
            if (icon) activity(chat,start+ImVec2(width-icon,(side-icon)/2),icon);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("##actions");
            ImGui::SameLine(0, 0);
            if (iconButton("##more", Icon::More, "Chat options")) ImGui::OpenPopup("##actions");
            if (ImGui::BeginPopup("##actions")) {
                ChatMenu(chat.id);
                if (pinned && !chat.pinned) wasUnpinned = chat.id;
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
    }
    if (!any) ImGui::TextDisabled("No matching chats");
    if (selected) {
        chats.select(selected);
        browser.visible=false;
        if (popup) ImGui::CloseCurrentPopup();
    }
    ImGui::PopStyleVar();
}

void WindowAIChat::DrawHeader(bool compact)
{
    const float em = ImGui::GetFontSize();
    const float side = ImGui::GetFrameHeight();
    const auto start = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = ImMax(side, 1.95f * em);
    const float y = start.y + (height - side) / 2;
    ImGui::SetCursorScreenPos({start.x, y});
    if (iconButton("##sidebar", Icon::Sidebar, "Conversations")) {
        if (compact) ImGui::OpenPopup("##chats");
        else sidebar = !sidebar;
    }
    ImGui::SetNextWindowSize({ImClamp(width, 13 * em, 18 * em), ImMin(26 * em, ImGui::GetWindowHeight())});
    if (ImGui::BeginPopup("##chats")) {
        DrawSidebar(true);
        ImGui::EndPopup();
    }

    auto offset=side+em*.5f;
    if (chats.vault.enabled()) {
        ImGui::SetCursorScreenPos(start+ImVec2(offset,y-start.y));
        if (ImGui::Button(browser.visible?"< Chat":"Vault")) browser.visible=!browser.visible;
        ImGui::SetItemTooltip("Ember's Vault");
        offset+=ImGui::GetItemRectSize().x+em*.6f;
    }
    if (!browser.visible && drawHistory) {
        ImGui::SetCursorScreenPos({start.x+offset,y});
        drawHistory(chats.current());
        offset=ImGui::GetItemRectMax().x-start.x+em*.5f;
    }
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.6f);
    const auto title = start + ImVec2(offset, (height - ImGui::GetFontSize()) / 2);
    if (width>offset+em) ellipsis(browser.visible?"Ember's Vault":chats.current().label(),title,width-offset-em*.5f,ImGuiCol_Text);
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy({width, height});
    ImGui::Separator();
}

void WindowAIChat::DrawApproval(float height)
{
    auto& chat=chats.current();
    auto& turn=chat.turns.back();
    auto& plan=turn.plan;
    const bool blocked=plan.blocked!=0;
    auto* step=!blocked && plan.pending() && plan.steps[plan.next].state==Step::Waiting ? &plan.steps[plan.next] : nullptr;
    if (!blocked && !step) return;
    ImGui::PushID(int(chat.turns.size()));
    ImGui::PushID(int(plan.next));
    if (ImGui::BeginChild("##approval",{0,height},ImGuiChildFlags_Borders)) {
        const auto beside=[](const char* title) {
            if (ImGui::GetItemRectMax().x+ImGui::GetStyle().ItemSpacing.x+ImGui::CalcTextSize(title).x+
                2*ImGui::GetStyle().FramePadding.x<ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x)
                ImGui::SameLine();
        };
        const bool replace=step && (step->action=="open_scene" || step->action=="new_scene") && sceneDirty && sceneDirty();
        const bool task=step && step->allowTask && !replace;
        const auto room=ImGui::GetContentRegionAvail();
        const float rows=room.x<(blocked?24.f:replace?21.f:task?18.f:12.f)*ImGui::GetFontSize()?2.f:1.f;
        const auto details=ImMax(ImGui::GetTextLineHeightWithSpacing()*2,room.y-rows*ImGui::GetFrameHeightWithSpacing());
        ImGui::BeginChild("##review",{0,details});
        ImGui::TextColored(EditorTheme::Warning,"%s",blocked?"Window access required":"Ember needs your approval");
        if (blocked) ImGui::TextWrapped("%s",turn.error.c_str());
        else {
            ImGui::TextWrapped("%s",step->approval.c_str());
            if (step->protection=="changes") ImGui::TextWrapped("Includes changes outside this task.");
            if (step->action=="build") ImGui::TextWrapped("%s",step->destination.c_str());
            for (auto key:{"path","object","window","instance","id","source","component"})
                if (step->args.contains(key)) ImGui::TextWrapped("%s   %s",key,step->args.at(key).dump().c_str());
            if (turn.image) ImGui::TextWrapped("%s",step->args.dump(2).c_str());
            else if (!step->reviewDetails.empty()) {
                if (ImGui::TreeNode("Affected scripts")) {
                    ImGui::TextWrapped("%s",step->reviewDetails.c_str());
                    ImGui::TreePop();
                }
            } else if (!step->args.empty() && ImGui::TreeNode("Details")) {
                ImGui::TextWrapped("%s",step->args.dump(2).c_str());
                ImGui::TreePop();
            }
        }
        ImGui::EndChild();
        if (blocked) {
            ImGui::BeginDisabled(chats.unavailable() && !(turn.localCapture && ai.enabled()));
            if (ImGui::Button("Allow once & retry")) chats.grant(false);
            beside("Always allow & retry");
            if (ImGui::Button("Always allow & retry")) chats.grant(true);
            ImGui::EndDisabled();
            beside("Dismiss");
            if (ImGui::Button("Dismiss")) chats.dismiss();
        } else {
            if (replace) {
                if (ImGui::Button("Save scene")) saveScene();
                beside("Discard and allow");
            }
            int choice=0;
            if (ImGui::Button(replace?"Discard and allow":"Allow once")) choice=1;
            if (task) {
                beside("Allow for task");
                if (ImGui::Button("Allow for task")) choice=2;
                for (auto& rule:Ember::approvalRules)
                    if (step->rule==rule.key) ImGui::SetItemTooltip("For the rest of this task only\n%s",rule.label);
            }
            beside("Reject");
            if (ImGui::Button("Reject")) choice=-1;
            if (choice) chats.approve(choice>0,choice==2);
        }
    }
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::PopID();
}

void WindowAIChat::DrawConversation()
{
    auto& chat = chats.current();
    if (shown != chat.id) {
        shown = chat.id;
        transcript.Reset();
        scroll = true;
    }
    const auto* problem = chats.unavailable();
    const float em = ImGui::GetFontSize();
    const float gap = ImGui::GetStyle().ItemSpacing.y;
    const auto room = ImGui::GetContentRegionAvail();
    const float height = composer.Height(chat.draft, room.x, room.y * .45f);
    const float bar=ImGui::GetFrameHeightWithSpacing()+(chats.vault.enabled()?ImGui::GetStyle().ScrollbarSize+gap:0.f);
    const float available = room.y - height - gap - bar;
    const bool needsApproval = !chat.turns.empty() && (chat.turns.back().plan.blocked ||
        (chat.busy() && chat.turns.back().plan.pending() && chat.turns.back().plan.steps[chat.turns.back().plan.next].state==Step::Waiting));
    const bool showActivity = chat.busy() && !needsApproval;
    const float cardHeight = needsApproval ? ImClamp(available*.55f,em*5,em*11) : 0;
    const float space = available - (needsApproval ? cardHeight+gap : showActivity ? em+gap : 0);
    const float taskHeight = checklistHeight(chat,space);
    const float pageHeight = ImMax(1.f, space - taskHeight - (taskHeight ? gap : 0));
    ImGui::PushID(chat.id);
    EmberTranscript::Selection selection;
    if (ImGui::BeginChild("Transcript", {0, pageHeight})) {
        if (!chats.vault.enabled() && !chats.vault.error.empty()) ImGui::TextWrapped("%s",chats.vault.error.c_str());
        if (!ai.skills.projectError.empty()) ImGui::TextWrapped("%s",ai.skills.projectError.c_str());
        if (!ai.skills.agents.empty() && !ai.skills.projectTrusted) {
            ImGui::TextWrapped("AGENTS.md has new instructions for every chat in this project.");
            if (ImGui::TreeNode("Review project instructions")) {
                ImGui::TextWrapped("%s",ai.skills.agents.c_str());
                if (ImGui::Button("Trust this version")) {
                    auto reviewed=ai.skills.agents;
                    try { ai.skills.trustProject(reviewed); }
                    catch (const std::exception& e) { composer.error=e.what(); }
                }
                ImGui::TreePop();
            }
        }
        const auto top = ImGui::GetCursorScreenPos();
        const bool atBottom = ImGui::GetScrollMaxY() - ImGui::GetScrollY() <= 2.f;
        const auto width = ImGui::GetContentRegionAvail().x;
        const auto center = [&](float w) { ImGui::SetCursorPosX(ImMax(0.f, (width - w) * .5f)); };
        if (chat.turns.empty()) {
            ImGui::SetCursorPosY(ImMax(0.f, (pageHeight - em * (problem ? 9 : 5)) * .45f));
            if (auto icon = ImGui::GetCurrentContext()->GetLabelIcon(Title)) {
                center(em * 2);
                ImGui::ImageWithBg(icon, {em * 2, em * 2}, {0,0}, {1,1}, {}, ImGui::GetStyleColorVec4(ImGuiCol_TextLink));
            }
            const char* text = problem ? "Set up Ember" : "What can I help with?";
            ImGui::PushFont(nullptr, em * 1.25f);
            center(ImGui::CalcTextSize(text).x);
            ImGui::TextWrapped("%s", text);
            ImGui::PopFont();
        }
        transcript.Begin();
        bool toggled=false;
        int index = 0;
        for (auto& turn : chat.turns) {
            transcript.Message(index++, true, turn.messages.user);
            const bool latest = &turn == &chat.turns.back();
            const auto& plan = turn.plan;
            ImGui::PushID(index);
            browser.cards(turn.attached);
            if (!turn.skillWarning.empty()) ImGui::TextWrapped("%s",turn.skillWarning.c_str());
            for (auto it=turn.skills.begin();it!=turn.skills.end();) {
                auto& [name,pin]=*it;
                ImGui::PushID(name.c_str());
                bool show=ImGui::TreeNode("skill","$%s   %s",name.c_str(),pin.second.c_str());
                ImGui::SetItemTooltip("Activated via %s. View instructions.",pin.second.c_str());
                if (show) {
                    try { ImGui::TextWrapped("%s",ai.skills.pinned(name,pin.first).instructions().c_str()); }
                    catch (...) { ImGui::TextDisabled("This version is unavailable."); }
                    ImGui::TreePop();
                }
                bool remove=false;
                if (latest && chat.task && !chat.busy()) {
                    if (!show) ImGui::SameLine();
                    remove=ImGui::SmallButton("Remove");
                }
                ImGui::PopID();
                if (remove) { turn.excluded.insert(name); it=turn.skills.erase(it); }
                else ++it;
            }
            drawActivity(turn,ai.verbosity(),latest && chat.busy(),toggled);
            if (ai.verbosity()!=Ember::Verbosity::Conversation && !chat.recentCaptures.empty()) {
                auto& shot=chat.recentCaptures.back();
                if (shot.captureId && std::ranges::any_of(plan.steps,[&](auto& step){return step.captureId==shot.captureId;}))
                    browser.capturePreview(shot);
            }
            if (chats.vault.enabled()) transcript.save=[&,n=index/2](auto language,auto text) {
                browser.snippet(n,std::string(language),std::string(text));
            };
            if (turn.progress.empty()) transcript.Message(index++, false, turn.messages.assistant, &turn);
            else transcript.Message(index++,false,turn.progress + "\n\n" + turn.messages.assistant,&turn);
            if (openDocs && chats.manual && !turn.messages.assistant.empty()) {
                for (auto& target : turn.docs) {
                    auto page = chats.manual->pages.find(target.substr(0,target.find('#')));
                    if (page == chats.manual->pages.end()) continue;
                    auto title = "Docs / " + page->second.title;
                    for (auto& section : page->second.sections)
                        if (target == page->first+"#"+section.anchor) title += " / "+section.heading;
                    ImGui::PushID(target.c_str());
                    if (ImGui::TextLink(title.c_str())) openDocs(target);
                    ImGui::PopID();
                }
            }
            if (turn.archived) {
                auto& task = *turn.archived;
                bool open = ImGui::TreeNodeEx("##archive",ImGuiTreeNodeFlags_SpanAvailWidth,
                    "%s   %zu/%zu   %s",task.state == Ember::Checklist::Complete ? "Completed" : "Cancelled",
                    task.done(),task.items.size(),task.title.c_str());
                ImGui::TextDisabled("%s",task.totals().c_str());
                if (open) {
                    objectives(task);
                    ImGui::TreePop();
                }
            }
            ImGui::PushID("generated");
            browser.cards(turn.generated);
            ImGui::PopID();
            if (!turn.error.empty() && !(latest && plan.blocked)) {
                ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Warning);
                ImGui::TextWrapped("%s", turn.error.c_str());
                ImGui::PopStyleColor();
                if (!problem && latest && !chat.task && !turn.archived && (turn.interrupted || turn.image)) {
                    if (ImGui::Button("Retry")) browser.retry();
                } else if (!problem && latest && !chat.task && !plan.dismissed && plan.steps.empty() && ImGui::Button("Retry")) {
                    if (chats.send(true)) scroll = true;
                }
            }
            ImGui::PopID();
        }
        selection = transcript.End();
        if (problem) {
            if (chat.turns.empty()) center(ImGui::CalcTextSize(problem).x);
            ImGui::TextWrapped("%s", problem);
            if (chat.turns.empty()) {
                ImGui::Spacing();
                center(ImGui::CalcTextSize("Configure Ember").x + 2 * ImGui::GetStyle().FramePadding.x);
            }
            if (ImGui::Button("Configure Ember")) configure();
        }
        if (!composer.error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Error);
            ImGui::TextWrapped("%s", composer.error.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::Dummy({1, em * .3f});
        if (scroll || (atBottom && !toggled)) {
            ImGui::SetScrollHereY(1.f);
            scroll = false;
        } else {
            const float size = ImGui::GetFrameHeight();
            ImGui::SetCursorScreenPos(top + ImVec2((room.x - size) / 2, ImGui::GetScrollY() + pageHeight - size - gap));
            if (iconButton("##latest", Icon::Bottom, "Jump to latest")) scroll = true;
        }
    }
    ImGui::EndChild();
    if (selection.action != EmberTranscript::Action::None) {
        chats.quote(selection.text, selection.action == EmberTranscript::Action::Side);
        focus = true;
    }
    // The selection menu can start a side chat. Never submit the previous draft
    // to the new thread, even if a keyboard shortcut arrives on this frame.
    if (chats.current().id == chat.id) {
        if (showActivity && chat.busy()) {
            auto& turn=chat.turns.back();
            auto& plan=turn.plan;
            std::string status;
            if (turn.queuedForEditor) status="Waiting for the editor";
            else if (chat.job) {
                auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-turn.started).count();
                status=std::format("Generating... {:.1f}s",seconds);
            } else if (plan.pending()) status=liveAction(plan.steps[plan.next]);
            if (plan.pending() && !plan.steps[plan.next].waitingFor.empty()) status=plan.steps[plan.next].waitingFor;
            const auto pos=ImGui::GetCursorScreenPos();
            activity(chat,pos,em);
            ellipsis(status,pos+ImVec2(em*1.35f,0),room.x-em*1.35f,ImGuiCol_TextDisabled);
            ImGui::Dummy({room.x,em});
        }
        if (chat.task) checklist(chats,taskHeight,ai.requestLimit());
        if (needsApproval) DrawApproval(cardHeight);
        if (chats.vault.enabled()) browser.controls();
        else {
            ImGui::SetNextItemWidth(em*8);
            EmberSettings::ModePicker(ai,composer.error);
        }
        const auto action = composer.Draw(ai, chat, height, !problem || chats.canCaptureLocally(), std::exchange(focus, false), &chats);
        if (action == EmberComposer::Action::Send && browser.submit()) focus = scroll = true;
        if (action == EmberComposer::Action::Stop) chats.stop();
    }
    ImGui::PopID();
}

void WindowAIChat::DrawChat()
{
    if (!chats.editor.execute) chats.sync();
    browser.begin();
    const float em = ImGui::GetFontSize();
    const auto available = ImGui::GetContentRegionAvail();
    const bool compact = available.x < 40 * em;
    if (sidebar && !compact) {
        const float width = ImMin(14.f * em, available.x * .27f);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
        if (ImGui::BeginChild("Conversations", {width, 0}, ImGuiChildFlags_AlwaysUseWindowPadding))
            DrawSidebar(false);
        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 0);
    }
    const float width = ImGui::GetContentRegionAvail().x;
    const float inset = ImClamp(width * .045f, em * .5f, em * 2.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(inset, em * .7f));
    if (ImGui::BeginChild("Chat", {}, ImGuiChildFlags_AlwaysUseWindowPadding,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::PopStyleVar();
        DrawHeader(compact);
        DrawDialogs();
        if (browser.visible) browser.draw();
        else DrawConversation();
    } else ImGui::PopStyleVar();
    ImGui::EndChild();
    browser.finish();
}
