#include "Docs.h"
#include "GameConfig.h"
#include "External/PugiXml/src/pugixml.hpp"
#include <algorithm>
#include "WindowDocs.h"
#include <misc/cpp/imgui_stdlib.h>

namespace
{
    std::string label(std::string path)
    {
        std::ranges::replace(path, '-', ' ');
        if (path == "API") return "C# API reference";
        return path;
    }

    bool button(const char* text, bool active)
    {
        ImGui::BeginDisabled(!active);
        const bool clicked = ImGui::SmallButton(text);
        ImGui::EndDisabled();
        return clicked;
    }
}

WindowDocs::WindowDocs()
{
    name = "Docs";
    manual.load(GameFiles::binaries() / "Resources/Docs");
    article.openPage = [this](auto link) { pending = manual.resolve(current.page,link); };
}

void WindowDocs::Open(const std::string& target)
{
    enabled = focus = true;
    Navigate(target);
}

void WindowDocs::Navigate(const std::string& target, size_t offset)
{
    auto hash = target.find('#');
    auto id = target.substr(0,hash);
    auto page = manual.pages.find(id);
    if (page == manual.pages.end()) return;
    if (hash != target.npos && offset == target.npos)
        for (auto& s : page->second.sections)
            if (s.anchor == target.substr(hash+1)) offset = s.offset;
    if (id != current.page || current.scroll > 0 || offset != target.npos) {
        back.push_back(current);
        forward.clear();
    }
    current = {id};
    for (auto at = id.find('/'); at != id.npos; at=id.find('/',at+1))
        expanded.insert(id.substr(0,at));
    article.Reset();
    article.highlight.clear();
    article.scrollTo = offset;
    restore = true;
}

void WindowDocs::History(std::vector<Location>& from, std::vector<Location>& to)
{
    to.push_back(current);
    current = from.back();
    from.pop_back();
    article.Reset();
    article.highlight.clear();
    article.scrollTo = std::string::npos;
    restore = true;
}

void WindowDocs::Load(pugi::xml_node node)
{
    std::string id = node.attribute("page").as_string();
    if (manual.pages.contains(id)) current = {id,node.attribute("scroll").as_float()};
    for (auto item : node.children("Open")) expanded.insert(item.attribute("folder").as_string());
}

void WindowDocs::Save(pugi::xml_node node) const
{
    for (auto key : {"page","scroll"}) if (!node.attribute(key)) node.append_attribute(key);
    node.attribute("page") = current.page.c_str();
    node.attribute("scroll") = current.scroll;
    while (node.remove_child("Open")) {}
    for (auto& path : expanded) node.append_child("Open").append_attribute("folder") = path.c_str();
}

void WindowDocs::Tree(const std::string& prefix)
{
    std::string last;
    for (auto& [id,page] : manual.pages) {
        if (!id.starts_with(prefix) || id == "index.md") continue;
        auto at = id.find('/',prefix.size());
        if (at == id.npos) {
            ImGui::PushID(id.c_str());
            if (ImGui::Selectable(page.title.c_str(),current.page == id)) pending = id;
            ImGui::SetItemTooltip("%s",page.title.c_str());
            ImGui::PopID();
            continue;
        }
        auto folder = id.substr(0,at);
        if (last == folder) continue;
        last = folder;
        ImGui::SetNextItemOpen(expanded.contains(folder),ImGuiCond_Always);
        if (ImGui::TreeNodeEx(folder.c_str(),ImGuiTreeNodeFlags_SpanAvailWidth,"%s",label(folder.substr(prefix.size())).c_str())) {
            expanded.insert(folder);
            Tree(folder+"/");
            ImGui::TreePop();
        } else expanded.erase(folder);
    }
}

void WindowDocs::Contents()
{
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##query","Search docs",&query,ImGuiInputTextFlags_EscapeClearsAll)) {
        results = manual.search(query);
        if (query.empty()) article.highlight.clear();
    }
    ImGui::Separator();
    if (ImGui::BeginChild("##topics")) {
        if (query.empty()) {
            if (ImGui::Selectable("Home",current.page=="index.md")) Navigate("index.md");
            Tree("");
        } else {
            ImGui::TextDisabled("%zu results",results.size());
            for (auto& hit : results) {
                ImGui::PushID(hit.target.c_str());
                if (ImGui::Selectable(hit.label.c_str())) {
                    Navigate(hit.target,hit.offset);
                    article.highlight = Docs::terms(query);
                    if (article.highlight.empty()) article.highlight.push_back(Docs::fold(query));
                }
                ImGui::SetItemTooltip("%s",hit.label.c_str());
                ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%s",hit.excerpt.c_str());
                ImGui::PopStyleColor();
                ImGui::Separator();
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();
}

void WindowDocs::Reader(bool compact)
{
    if (compact) {
        if (ImGui::SmallButton("Search & topics")) ImGui::OpenPopup("##browse");
        ImGui::SetNextWindowSize({280,380},ImGuiCond_Appearing);
        if (ImGui::BeginPopup("##browse")) {
            Contents();
            ImGui::EndPopup();
        }
    } else if (ImGui::SmallButton(sidebar ? "Hide topics" : "Topics")) sidebar = !sidebar;
    if (ImGui::GetContentRegionAvail().x > 305) ImGui::SameLine();
    if (button("Back",!back.empty())) History(back,forward);
    ImGui::SameLine();
    if (button("Forward",!forward.empty())) History(forward,back);
    ImGui::SameLine();
    if (ImGui::SmallButton("Home")) Navigate("index.md");
    auto it = manual.pages.find(current.page);
    if (it == manual.pages.end()) {
        ImGui::TextWrapped("The documentation is missing. Check Resources/Docs beside the editor.");
        return;
    }
    const auto& page = it->second;
    if (current.page.contains('/')) {
        auto folder = current.page.substr(0,current.page.rfind('/'));
        if (ImGui::TextLink(label(folder).c_str())) ImGui::OpenPopup("##siblings");
        ImGui::SetNextWindowSizeConstraints({0,0},{FLT_MAX,ImGui::GetFontSize()*19});
        if (ImGui::BeginPopup("##siblings")) {
            Tree(folder+"/");
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("> %s",page.title.c_str());
    }
    ImGui::Separator();
    if (ImGui::BeginChild("##article",{},ImGuiChildFlags_AlwaysUseWindowPadding)) {
        if (restore) ImGui::SetScrollY(current.scroll);
        else current.scroll = ImGui::GetScrollY();
        restore = false;
        article.Begin();
        article.Message(0,false,page.text,nullptr,current.page);
        auto action = article.End();
        if (action.action != EmberTranscript::Action::None && quote)
            quote("Lightsteam Docs / "+page.title+"\n"+action.text,action.action==EmberTranscript::Action::Side);
        if (current.page == "index.md") {
            if (ImGui::BeginTable("##cards",ImGui::GetContentRegionAvail().x > 360 ? 2 : 1)) {
                for (auto& card : std::initializer_list<std::pair<const char*,const char*>>{
                        {"Getting started","Getting-started/Overview.md"},{"Editor","Editor/Scene.md"},
                        {"Assets and rendering","Assets/Import.md"},{"C# scripting","Scripting/Behaviours.md"},
                        {"C# API reference","API/Behaviour.md"},{"Ember","Editor/Ember.md"},
                        {"Building games","Building/Export.md"},{"Troubleshooting","Troubleshooting/Diagnostics.md"}}) {
                    ImGui::TableNextColumn();
                    if (ImGui::Button(card.first,{-1,ImGui::GetFrameHeight()*2})) pending = card.second;
                }
                ImGui::EndTable();
            }
        } else {
            ImGui::Separator();
            if (it != manual.pages.begin() && ImGui::Button("< Previous")) pending = std::prev(it)->first;
            if (it != manual.pages.begin()) ImGui::SameLine();
            if (std::next(it) != manual.pages.end() && ImGui::Button("Next >")) pending = std::next(it)->first;
        }
    }
    ImGui::EndChild();
}

void WindowDocs::Update()
{
    if (!ImGui::FindWindowByName("Docs") && !ImGui::FindWindowSettingsByID(ImHashStr("Docs"))) {
        ImGui::SetNextWindowSize({860,620});
        for (auto title : {"Scene","Game"}) {
            auto* panel = ImGui::FindWindowByName(title);
            if (panel && panel->DockId) { ImGui::SetNextWindowDockID(panel->DockId); break; }
        }
    }
    if (std::exchange(focus,false)) ImGui::SetNextWindowFocus();
    if (BeginWindow(ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const auto room = ImGui::GetContentRegionAvail();
        const auto em = ImGui::GetFontSize();
        const bool compact = room.x < 30*em;
        if (!compact && sidebar) {
            ImGui::SetNextWindowSizeConstraints({9*em,0},{room.x*.46f,FLT_MAX});
            ImGui::PushStyleColor(ImGuiCol_ChildBg,ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
            if (ImGui::BeginChild("##contents",{14*em,0},
                    ImGuiChildFlags_ResizeX | ImGuiChildFlags_AlwaysUseWindowPadding)) Contents();
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::SameLine();
        }
        if (ImGui::BeginChild("##reader")) Reader(compact);
        ImGui::EndChild();
        if (!pending.empty()) Navigate(std::exchange(pending,{}));
    }
    ImGui::End();
}
