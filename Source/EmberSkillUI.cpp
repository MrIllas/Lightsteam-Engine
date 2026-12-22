#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberSkillUI.h"
#include "Docs.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <utility>

namespace Ember
{
namespace
{
    void SDLCALL folderChosen(void* data,const char* const* list,int)
    {
        std::unique_ptr<std::promise<std::string>> result(static_cast<std::promise<std::string>*>(data));
        result->set_value(list && *list ? *list : "");
    }

    void inspect(const Skill& item)
    {
        ImGui::TextWrapped("%s",item.description.c_str());
        if (item.scripts) ImGui::TextWrapped("This package includes scripts. Ember cannot run them.");
        for (auto& [file,content]:item.files) {
            if (ImGui::TreeNode(file.c_str(),"%s   %s",file.c_str(),sizeLabel(content.size()).c_str())) {
                if (content.contains('\0')) ImGui::TextDisabled("Binary file");
                else {
                    ImGui::PushTextWrapPos(0);
                    ImGui::TextUnformatted(content.data(),content.data()+(std::min)(content.size(),size_t(65536)));
                    ImGui::PopTextWrapPos();
                }
                ImGui::TreePop();
            }
        }
    }

    void reload(ImGuiID id,int cursor)
    {
        if (auto* state=ImGui::GetInputTextState(id)) {
            state->ReloadUserBufAndKeepSelection();
            state->ReloadSelectionStart=state->ReloadSelectionEnd=cursor;
        }
    }
}

void SkillSettings::draw(Skills& skills)
{
    auto attempt=[&](auto fn) {
        try { notice.clear(); fn(); }
        catch (const std::exception& e) { notice=e.what(); }
    };
    if (ImGui::Button("Import folder...") && !chosen.valid()) {
        auto result=new std::promise<std::string>;
        chosen=result->get_future();
        SDL_ShowOpenFolderDialog(folderChosen,result,nullptr,nullptr,false);
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) skills.refresh(true);
    ImGui::TextWrapped("Skills are shared across your projects. Manual skills run when named. Automatic skills let the model decide from their descriptions.");
    ImGui::SetNextItemWidth(180);
    if (ImGui::SliderInt("Parallel subagents",&skills.concurrency,1,8, "%d",ImGuiSliderFlags_AlwaysClamp))
        attempt([&]{skills.save();});
    ImGui::SetItemTooltip("Read-only assignments share the parent's request limit.");
    if (ImGui::Checkbox("Text only (no tool calling)",&skills.textOnly)) attempt([&]{skills.save();});
    if (skills.textOnly) ImGui::TextWrapped("Manual skills and AGENTS.md remain available. Automatic selection, subagents and editor actions require tools.");
    if (chosen.valid() && chosen.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
        auto path=chosen.get();
        if (!path.empty()) attempt([&]{ pending.reset(); pending=inspectSkill(native(path)); });
    }
    if (!notice.empty()) ImGui::TextWrapped("%s",notice.c_str());
    if (!skills.error.empty()) ImGui::TextWrapped("%s",skills.error.c_str());
    if (pending) {
        ImGui::SeparatorText("Review import");
        ImGui::TextWrapped("$%s   %s",pending->name.c_str(),pending->title.c_str());
        inspect(*pending);
        bool duplicate=skills.entries.contains(pending->name);
        ImGui::TextWrapped("Only trust instructions and resources you are willing to share with the selected provider.");
        if (duplicate) ImGui::TextWrapped("A skill with this name exists. Replacing it keeps the engine original available for restore.");
        if (ImGui::Button(duplicate?"Trust and replace":"Trust and import"))
            attempt([&]{skills.install(*pending,duplicate); pending.reset();});
        ImGui::SameLine();
        if (ImGui::Button("Cancel import")) pending.reset();
    }
    ImGui::Separator();
    ImGui::InputTextWithHint("##findSkill","Search skills",&search);
    auto term=lowerCase(search);
    for (auto& [name,item]:skills.entries) {
        if (!lowerCase(name+" "+item.title+" "+item.description).contains(term)) continue;
        ImGui::PushID(name.c_str());
        ImGui::Separator();
        if (ImGui::Checkbox("##enabled",&item.enabled)) attempt([&]{ skills.save(); });
        ImGui::SetItemTooltip("Enable $%s",name.c_str());
        ImGui::SameLine();
        ImGui::TextWrapped("%s   $%s",item.title.c_str(),name.c_str());
        ImGui::TextDisabled("%s",item.bundled?"Engine default":"User skill");
        ImGui::SetItemTooltip("%s",utf8(skills.folder(item)).c_str());
        ImGui::SameLine();
        int mode=item.automatic;
        ImGui::SetNextItemWidth(130);
        if (ImGui::Combo("##activation",&mode,"Manual\0Automatic\0")) {
            item.automatic=mode==1;
            attempt([&]{skills.save();});
        }
        ImGui::TextWrapped("%s",item.description.c_str());
        if (!item.trusted) ImGui::TextWrapped("The files changed. Review them before using this version.");
        if (ImGui::TreeNode("View instructions and files")) {
            inspect(item);
            if (!item.trusted && ImGui::Button("Trust this version"))
                attempt([&]{skills.trust(item); item.trusted=true;});
            ImGui::TreePop();
        }
        bool remove=false;
        if (!item.bundled) {
            auto action=skills.defaults.contains(name)?"Restore engine default":"Remove";
            if (removing==name) {
                if (ImGui::Button("Confirm removal")) remove=true;
                ImGui::SameLine();
                if (ImGui::Button("Cancel")) removing.clear();
            } else if (ImGui::Button(action)) removing=name;
        }
        ImGui::PopID();
        if (remove) {
            attempt([&]{skills.remove(name);});
            removing.clear();
            break;
        }
    }
}

void MentionInput::search(Skills& skills,Chats* chats)
{
    candidates.clear();
    auto term=lowerCase(query.substr(1));
    auto matches=[&](const std::string& value){return lowerCase(value).contains(term);};
    for (auto& [name,item]:skills.entries)
        if (item.available() && matches(name+" "+item.title+" "+item.description))
            candidates.push_back({"Skills",name,name,item.description});
    if (!chats || query.front()!='@') return;
    if (chats->editor.execute) try {
        if (chats->vault.identify) {
            std::map<std::string,std::string> paths;
            for (auto& asset:chats->editor.execute({"assets",Json::object(),Access::Library})) {
                auto path=asset.value("path","");
                if (!path.starts_with("Assets/") || !matches(path)) continue;
                auto id=asset.value("id","");
                if (id.empty() || paths.contains(path)) id=chats->vault.identify(path);
                if (!id.empty()) paths[path]=id;
            }
            for (auto& [path,id]:paths) candidates.push_back({"Files",path,id,path});
        }
        for (auto& node:chats->editor.execute({"hierarchy",Json::object(),Access::Hierarchy})) {
            auto name=node.value("name","");
            if (matches(name)) candidates.push_back({"Scene Objects",name,node.at("id"),node.at("id")});
        }
    } catch (const std::exception&) {}
    if (chats->manual) for (auto& [id,page]:chats->manual->pages)
        if (matches(page.title+" "+id)) candidates.push_back({"Docs",page.title,id,id});
}

bool MentionInput::draw(const char* label,std::string& value,ImVec2 size,Skills& skills,Conversation* chat,Chats* chats)
{
    auto id=ImGui::GetID(label);
    if (owner!=id) { owner=id; query.clear(); closed.clear(); candidates.clear(); }
    if (!candidates.empty() && (end>value.size() || value.compare(start,end-start,query)!=0)) {
        candidates.clear();
        query.clear();
    }
    bool open=!candidates.empty() && ImGui::GetActiveID()==id;
    auto select=[&] {
        auto& item=candidates[selected];
        std::string token=query.front()+item.label;
        if (item.group!="Skills" && chat) {
            auto ref=std::pair{item.group,item.id};
            std::string prefix="@["+item.group+": "+item.label;
            token=prefix+"]";
            for (int n=2;chat->mentions.contains(token) && chat->mentions.at(token)!=ref;++n)
                token=prefix+" #"+std::to_string(n)+"]";
            chat->mentions[token]=ref;
        }
        value.replace(start,end-start,token+" ");
        reload(id,int(start+token.size()+1));
        candidates.clear();
        query.clear();
    };
    bool handled=false;
    if (open) {
        for (auto key:{ImGuiKey_Enter,ImGuiKey_KeypadEnter,ImGuiKey_Tab,ImGuiKey_Escape,ImGuiKey_UpArrow,ImGuiKey_DownArrow}) {
            if (!ImGui::IsKeyPressed(key,ImGuiInputFlags_Repeat,id)) continue;
            ImGui::SetKeyOwner(key,ImGui::GetID("##completion"),ImGuiInputFlags_LockThisFrame);
            if (key==ImGuiKey_Escape) { closed=query; candidates.clear(); }
            else if (key==ImGuiKey_UpArrow || key==ImGuiKey_DownArrow)
                selected=(selected+int(candidates.size())+(key==ImGuiKey_UpArrow?-1:1))%int(candidates.size());
            else select();
            handled=true;
            break;
        }
    }
    auto top=ImGui::GetCursorScreenPos();
    auto padding=ImGui::GetStyle().FramePadding;
    auto flags=ImGuiInputTextFlags_WordWrap;
    bool enter=ImGui::InputTextMultiline(label,&value,size,flags | (chat?
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CtrlEnterForNewLine:0));
    bool active=ImGui::IsItemActive();
    auto* state=ImGui::GetInputTextState(id);
    size_t cursor=active && state ? (std::min)(size_t(state->GetCursorPos()),value.size()) : value.size();
    if (handled && !candidates.empty() && state) { state->SetSelection(int(end),int(end)); cursor=end; }
    if (active && !handled) {
        end=cursor;
        start=end;
        while (start && (std::isalnum((unsigned char)value[start-1]) || value[start-1]=='-' || value[start-1]=='_')) --start;
        std::string next;
        if (start && (value[start-1]=='$' || (chat && value[start-1]=='@')) &&
            (start==1 || std::isspace((unsigned char)value[start-2]) || value[start-2]=='(')) {
            --start;
            next=value.substr(start,end-start);
        }
        if (next!=query) {
            if (next!=closed) closed.clear();
            query=next;
            selected=0;
            candidates.clear();
            if (!query.empty() && closed.empty()) search(skills,chats);
        }
    }
    if (chat && value.find_first_of("$@")!=value.npos) {
        auto* draw=ImGui::GetWindowDrawList();
        draw->PushClipRect(top,top+size,true);
        const char* text=value.c_str();
        auto finish=text+value.size();
        float font=ImGui::GetFontSize();
        float wrap=ImMax(1.f,size.x-2*padding.x-ImGui::GetStyle().ScrollbarSize);
        auto line=text;
        auto at=top+padding-(active && state?state->Scroll:ImVec2());
        while (line<finish && at.y<top.y+size.y) {
            auto stop=ImFontCalcWordWrapPositionEx(ImGui::GetFont(),font,line,finish,wrap,ImDrawTextFlags_WrapKeepBlanks);
            for (auto p=line;p<stop;++p) {
                if (*p!='$' && *p!='@') continue;
                auto q=p+1;
                if (q<finish && *q=='[') {
                    auto close=value.find(']',q-text);
                    if (close==value.npos) continue;
                    q=text+close+1;
                    if (!chat->mentions.contains(std::string(p,q))) continue;
                } else {
                    while (q<finish && (std::isalnum((unsigned char)*q) || *q=='-')) ++q;
                    if (!skills.entries.contains(std::string(p+1,q))) continue;
                }
                auto x=at+ImVec2(ImGui::CalcTextSize(line,p).x,0);
                auto y=x+ImVec2(ImGui::CalcTextSize(p,(std::min)(q,stop)).x,font);
                draw->AddRectFilled(x,y,ImGui::GetColorU32(ImGuiCol_TextLink,.25f),3);
                if (ImGui::IsMouseHoveringRect(x,y)) {
                    ImGui::SetTooltip("Right-click to remove %s",std::string(p,q).c_str());
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
                        int offset=int(p-text);
                        value.erase(offset,q-p);
                        reload(id,offset);
                        candidates.clear();
                        query.clear();
                        finish=stop=line;
                        break;
                    }
                }
            }
            if (stop==finish) break;
            line=stop+(*stop=='\n' || stop==line);
            at.y+=font;
        }
        draw->PopClipRect();
    }
    if (!candidates.empty() && (active || open)) {
        auto viewport=ImGui::GetWindowViewport();
        float h=ImMin(ImGui::GetTextLineHeightWithSpacing()*ImMin(9,int(candidates.size())+1)+16,viewport->WorkSize.y*.45f);
        float w=ImMin(ImMax(size.x,280.f),ImMin(viewport->WorkSize.x,540.f));
        float y=top.y-h;
        if (y<viewport->WorkPos.y) y=ImMin(top.y+size.y,viewport->WorkPos.y+viewport->WorkSize.y-h);
        ImGui::SetNextWindowPos({ImMin(top.x,viewport->WorkPos.x+viewport->WorkSize.x-w),y});
        ImGui::SetNextWindowSize({w,h});
        ImGui::SetNextWindowViewport(viewport->ID);
        int click=-1;
        if (ImGui::Begin(chat?"##chatMentions":"##projectMentions",nullptr,ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav)) {
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
            for (int i=0;i<int(candidates.size());++i) {
                auto& item=candidates[i];
                ImGui::PushID(i);
                if (ImGui::Selectable((item.group+"    "+item.label).c_str(),i==selected,ImGuiSelectableFlags_SelectOnClick)) click=i;
                ImGui::SetItemTooltip("%s",item.description.c_str());
                if (i==selected && (handled || !open)) ImGui::SetScrollHereY();
                ImGui::PopID();
            }
        }
        ImGui::End();
        if (click>=0) { selected=click; select(); ImGui::ActivateItemByID(id); }
    }
    return enter && !handled;
}

void ProjectInstructions::draw()
{
    if (!skills) return;
    auto& library=*skills;
    if (!library.projectError.empty()) ImGui::TextWrapped("%s",library.projectError.c_str());
    auto id=ImGui::GetID("##agents");
    auto reset=[&] {
        original=text=library.agents;
        reload(id,int(text.size()));
        notice.clear();
    };
    if (text==original && original!=library.agents) reset();
    bool conflict=original!=library.agents;
    ImGui::TextWrapped("Saved instructions apply to every Ember chat in this project. Mention skills with $ and describe when to use them.");
    for (auto& name:skillNames(text,false)) {
        auto it=library.entries.find(name);
        if (it==library.entries.end() || !it->second.available()) ImGui::TextWrapped("Unavailable skill $%s",name.c_str());
    }
    if (conflict) {
        ImGui::TextWrapped("AGENTS.md changed on disk. Save is blocked to protect both edits.");
        if (ImGui::TreeNode("Compare saved version")) {
            ImGui::TextWrapped("%s",library.agents.c_str());
            ImGui::TreePop();
        }
        if (ImGui::Button("Discard draft and reload")) reset();
        if (ImGui::Button("Keep draft for merging")) original=library.agents;
    }
    if (!notice.empty()) ImGui::TextWrapped("%s",notice.c_str());
    ImGui::SetNextItemWidth(110);
    ImGui::Combo("##view",&mode,"Source\0Split\0Preview\0");
    ImGui::SameLine();
    ImGui::BeginDisabled(conflict || text==original || !library.projectError.empty());
    bool save=ImGui::Button("Save");
    ImGui::EndDisabled();
    if (text!=original) { ImGui::SameLine(); ImGui::TextDisabled("Modified"); }
    bool trust=false;
    if (!library.projectTrusted && !library.agents.empty() && text==original) {
        ImGui::TextWrapped("Review this project's instructions before sharing them with Ember.");
        trust=ImGui::Button("Trust saved instructions");
    }
    auto size=ImGui::GetContentRegionAvail();
    size.y=ImMax(160.f,size.y-5);
    size.x=ImMax(1.f,mode==1?(size.x-ImGui::GetStyle().ItemSpacing.x)*.5f:size.x);
    if (mode!=2) {
        input.draw("##agents",text,size,library);
        if (ImGui::IsItemActive() && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S,false) && !conflict && text!=original) save=true;
    }
    if (mode==1) ImGui::SameLine();
    if (mode!=0) {
        if (ImGui::BeginChild("##preview",size,ImGuiChildFlags_Borders)) {
            preview.Begin();
            preview.Message(0,false,text);
            preview.End(false);
        }
        ImGui::EndChild();
    }
    try {
        if (trust) library.trustProject(original);
        if (save) { library.saveProject(original,text); original=text; notice="Saved AGENTS.md"; }
    } catch (const std::exception& e) { notice=e.what(); }
}
}
