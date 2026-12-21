#include "Application.h"
#include "WindowCodeEditor.h"
#include "ModuleEditor.h"
#include "LibraryFiles.h"
#include "ProjectCatalog.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ShaderManager.h"
#include "GameTime.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <string_view>

using namespace Authoring;
using ScriptUI::mark;

namespace {
WindowCodeEditor& codeEditor() { return *EditorProperties::Instance()->codeEditor; }

// Resolve on use so removing a resource can never leave a dangling pointer in a tab.
ResourceShader* shaderResource(const std::string& id)
{
    const auto& resources = ResourceProperties::Instance()->resources;
    auto it = resources.find(id);
    if (it == resources.end() || !it->second || it->second->GetType() != RESOURCE_TYPE::SHADER) return nullptr;
    return static_cast<ResourceShader*>(it->second);
}

bool dirtyScripts()
{
    for (const auto& [path, doc] : project().buffers())
        if (doc.dirty()) return true;
    return false;
}
} // namespace

namespace ScriptUI {
ModuleScene& scene() { return codeEditor().Scene(); }
bool report(const Result& result) { return codeEditor().Report(result); }
bool control(Control cmd) { return report(project().control(scene(), cmd)); }
void open(const std::string& path, int line, int column) { codeEditor().OpenScript(path, line, column); }
void newBehaviour(const std::string& folder) { codeEditor().NewBehaviour(folder); }
void deleteScript(const std::string& path) { codeEditor().DeleteScript(path); }
} // namespace ScriptUI

WindowCodeEditor::WindowCodeEditor(Application& application) : app(application) { name = "Code Editor"; }

WindowCodeEditor::Tab::Tab(bool script)
{
    editor.SetLanguage(TextEditor::LookupLanguage(script ? "C#" : "GLSL"));
    editor.SetInsertSpacesOnTabs(false);
    editor.SetAutoIndentEnabled(true);
    editor.SetShowMatchingBrackets(true);
    editor.SetCompletePairedGlyphs(true);
    editor.SetShowCodeBlockLines(true);
    editor.SetLineFoldingEnabled(true);
    editor.SetShowLineNumbersEnabled(true);
    editor.SetSmoothScrollingEnabled(true);
    editor.SetTransactionCallback([this](const auto&) { modified = true; });
}

void WindowCodeEditor::Start()
{
    app.canQuit = [] { return codeEditor().RequestExit(); };
    auto& p = project();
    if (Report(p.refresh()) && !p.buffers().empty()) Report(p.compile());
}

ModuleScene& WindowCodeEditor::Scene() const { return *app.scene; }

bool WindowCodeEditor::Report(const Result& result)
{
    notice = result.ok ? "" : result.message();
    if (!result.ok) LOG(LOG_TYPE::ERRO, "%s", notice.c_str());
    return result.ok;
}

void WindowCodeEditor::PollProject()
{
    auto& p = project();
    p.poll();
    const double now = ImGui::GetTime();
    if (now >= scan) {
        scan = now + 1;
        auto old = p.version();
        auto r = p.refresh();
        if (!r.ok)
            Report(r);
        else if (old != p.version() && p.autoCompile && !dirtyScripts())
            Report(p.compile());
    }
    if (observed != p.version()) {
        observed = p.version();
        analyzeAt = now + .4;
    }
    status = p.status();
    if (!p.busy() && analyzeAt && now >= analyzeAt && status.at("requested") != observed) {
        analyzeAt = 0;
        Report(p.compile(true, true));
        status = p.status();
    }

    const auto state = status.value("state", "");
    const auto label = state + "    revision " + std::to_string(status.value("requested", uint64_t{}));
    if (lastBuild != label) {
        lastBuild = label;
        auto type = state == "Failed" ? LOG_TYPE::ERRO : state == "Compiled" ? LOG_TYPE::SUCCESS : LOG_TYPE::ENGINE;
        LOG(type, "C# %s    %zu diagnostic(s)", label.c_str(), status.at("diagnostics").size());
    }

    std::erase_if(tabs, [&](const auto& item) {
        const auto& [path, tab] = item;
        return tab.IsScript() ? !p.buffers().contains(path) : !shaderResource(tab.shaderId);
    });
    if (!tabs.contains(focus)) focus.clear();
}

void WindowCodeEditor::Focus(const std::string& path, Tab& tab)
{
    enabled = true;
    focus = path;
    tab.editor.SetFocus();
}

void WindowCodeEditor::OpenShader(const std::string& uuid)
{
    auto shader = shaderResource(uuid);
    if (!shader) {
        LOG(LOG_TYPE::ERRO, "Shader unavailable: %s", uuid.c_str());
        return;
    }
    const auto path = shader->GetAssetsFile();
    if (!tabs.contains(path)) {
        try {
            auto text = GameFiles::read(Projects::fromUtf8(path));
            auto& tab = tabs.try_emplace(path, false).first->second;
            tab.shaderId = uuid;
            tab.editor.SetText(text);
            tab.savedText = tab.editor.GetText();
        }
        catch (const std::exception& e) {
            LOG(LOG_TYPE::ERRO, "Cannot open shader: %s", e.what());
            return;
        }
    }
    Focus(path, tabs.at(path));
}

void WindowCodeEditor::AssetMoved(const std::string& from, const std::string& to)
{
    // Extract the map node so editor state and the tab's callbacks stay together.
    const auto remap = [&](std::string& path) {
        if (LibraryFiles::Contains(from, path)) path.replace(0, from.size(), to);
    };
    for (auto it = tabs.begin(); it != tabs.end(); ) {
        auto current = it++;
        if (!LibraryFiles::Contains(from, current->first)) continue;
        auto tab = tabs.extract(current);
        remap(tab.key());
        tabs.insert(std::move(tab));
    }
    const bool activeMoved = LibraryFiles::Contains(from, activePath);
    remap(activePath);
    remap(focus);
    remap(closing);
    if (activeMoved) focus = activePath;
}

bool WindowCodeEditor::PrepareDeleteShader(const std::string& path)
{
    auto it = tabs.find(path);
    if (it == tabs.end() || it->second.IsScript()) return true;
    if (it->second.shaderDirty) {
        Focus(path, it->second);
        notice = "Save or discard edits before deleting " + path;
        LOG(LOG_TYPE::ATTENTION, "%s", notice.c_str());
        return false;
    }
    tabs.erase(it);
    return true;
}

void WindowCodeEditor::SyncScript(const std::string& path, Tab& tab)
{
    const auto& doc = project().buffers().at(path);
    if (tab.revision == doc.revision) return;
    if (!tab.revision)
        tab.editor.SetText(doc.text);
    else if (tab.editor.GetText() != doc.text)
        tab.editor.ReplaceAllText(doc.text);
    tab.revision = doc.revision;
    tab.modified = false;
}

void WindowCodeEditor::OpenScript(const std::string& path, int line, int column)
{
    if (!project().buffers().contains(path)) {
        notice = "Source unavailable: " + path;
        LOG(LOG_TYPE::ERRO, "%s", notice.c_str());
        return;
    }
    auto& tab = tabs.try_emplace(path, true).first->second;
    SyncScript(path, tab);
    if (line > 0) tab.editor.SetCursor({size_t(line - 1), size_t(std::max(0, column - 1))});
    Focus(path, tab);
}

bool WindowCodeEditor::Tab::Dirty(const std::string& path) const
{
    if (!IsScript()) return shaderDirty;
    auto it = project().buffers().find(path);
    return it != project().buffers().end() && it->second.dirty();
}

bool WindowCodeEditor::Dirty() const
{
    if (dirtyScripts()) return true;
    for (const auto& [path, tab] : tabs)
        if (tab.shaderDirty) return true;
    return false;
}

bool WindowCodeEditor::Save(const std::string& path)
{
    auto& tab = tabs.at(path);
    if (tab.IsScript()) return Report(project().save(path, tab.revision));

    auto shader = shaderResource(tab.shaderId);
    auto text = tab.editor.GetText();
    tab.saveError = !shader || !ShaderManager::SaveSource(shader, text);
    if (tab.saveError) {
        notice = "Cannot save " + path + ". Check Console.";
        return false;
    }
    notice.clear();
    tab.savedText = std::move(text);
    tab.shaderDirty = false;
    tab.compilationError = ShaderManager::ImportToProject(shader);
    return true;
}

bool WindowCodeEditor::SaveAll()
{
    if (!Report(project().saveAll())) return false;
    for (auto& [path, tab] : tabs)
        if (tab.shaderDirty && !Save(path)) return false;
    return true;
}

bool WindowCodeEditor::DiscardScript(const std::string& path)
{
    const auto& buffers = project().buffers();
    return !buffers.contains(path) || Report(project().reload(path, buffers.at(path).revision));
}

bool WindowCodeEditor::RequestExit()
{
    if (allowQuit || !Dirty()) return true;
    pendingClose = Close::Exit;
    closing.clear();
    return false;
}

void WindowCodeEditor::EditMenu(TextEditor& editor)
{
    bool ro = editor.IsReadOnlyEnabled();

    if (ImGui::MenuItem("Undo", "Ctrl+Z", nullptr, !ro && editor.CanUndo())) editor.Undo();
    if (ImGui::MenuItem("Redo", "Ctrl+Y", nullptr, !ro && editor.CanRedo())) editor.Redo();

    ImGui::Separator();

    if (ImGui::MenuItem("Copy", "Ctrl+C", nullptr, editor.AnyCursorHasSelection())) editor.Copy();
    if (ImGui::MenuItem("Cut", "Ctrl+X", nullptr, !ro && editor.AnyCursorHasSelection())) editor.Cut();
    if (ImGui::MenuItem("Delete", "Del", nullptr, !ro && editor.AnyCursorHasSelection()))
        editor.FilterSelections([](std::string_view) { return std::string{}; });
    if (ImGui::MenuItem("Paste", "Ctrl+V", nullptr, !ro && ImGui::GetClipboardText() != nullptr)) editor.Paste();

    ImGui::Separator();

    if (ImGui::MenuItem("Select all", "Ctrl+A")) editor.SelectAll();

    if (ImGui::MenuItem("Find / Replace", "Ctrl+F")) editor.OpenFindReplaceWindow();
}

void WindowCodeEditor::ViewMenu()
{
    ImGui::MenuItem("Minimap", nullptr, &minimap);
    ImGui::MenuItem("Word wrap", nullptr, &wordWrap);
    ImGui::MenuItem("Show whitespace", nullptr, &showWhitespace);
    ImGui::Separator();
    if (ImGui::MenuItem("Dark palette")) palette = TextEditor::GetDarkPalette();
    if (ImGui::MenuItem("Light palette")) palette = TextEditor::GetLightPalette();
    if (ImGui::MenuItem("Retro blue palette")) {
        palette = TextEditor::GetDarkPalette();
        using Color = TextEditor::Color;
        auto set = [&](Color color, ImU32 value) { palette[static_cast<size_t>(color)] = value; };
        set(Color::text, 0xff00ffff);
        set(Color::keyword, 0xffffff00);
        set(Color::declaration, 0xffffffff);
        set(Color::number, 0xff00ff00);
        set(Color::string, 0xff808000);
        set(Color::punctuation, 0xffffffff);
        set(Color::preprocessor, 0xff008000);
        set(Color::identifier, 0xff00ffff);
        set(Color::comment, 0xff808080);
        set(Color::background, 0xff800000);
        set(Color::cursor, 0xff0080ff);
        set(Color::selection, 0x80ffff00);
        set(Color::lineNumber, 0xff808000);
        set(Color::currentLineHighlight, 0x40000000);
        set(Color::currentLineHighlightBorder, 0x40000000);
    }
}

void WindowCodeEditor::ScriptsMenu(bool script)
{
    auto& p = project();
    if (ImGui::MenuItem("Compile Scripts")) Report(p.compile());
    mark("Compile");
    if (ImGui::MenuItem("Compile on save", nullptr, p.autoCompile)) p.setAutoCompile(!p.autoCompile);
    if (ImGui::BeginMenu("Search project")) {
        bool enter =
            ImGui::InputTextWithHint("##search", "Search all scripts", &findText, ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::MenuItem("Search") || enter) {
            results = p.search(findText);
            description = std::to_string(results.size()) + " location(s)";
            showLocations = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndMenu();
    }
    ImGui::Separator();
    ImGui::BeginDisabled(!script);
    if (ImGui::MenuItem("Format")) command = Language::Format;
    if (ImGui::MenuItem("Suggest", "Ctrl+Space")) command = Language::Complete;
    if (ImGui::MenuItem("Signature", "Ctrl+Shift+Space")) command = Language::Signature;
    if (ImGui::MenuItem("Definition", "F12")) command = Language::Definition;
    if (ImGui::MenuItem("References", "Shift+F12")) command = Language::References;
    if (ImGui::BeginMenu("Rename")) {
        bool enter =
            ImGui::InputTextWithHint("##rename", "New symbol", &renameTo, ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::MenuItem("Rename symbol") || enter) {
            command = Language::Rename;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndMenu();
    }
    ImGui::EndDisabled();
}

void WindowCodeEditor::MenuBar(Tab* tab)
{
    if (!ImGui::BeginMenuBar()) return;
    bool file = ImGui::BeginMenu("File");
    mark("FileMenu");
    if (file) {
        if (ImGui::MenuItem("New behaviour...")) NewBehaviour("Assets");
        mark("New");
        if (ImGui::BeginMenu("Open")) {
            for (const auto& [path, doc] : project().buffers())
                if (ImGui::MenuItem(path.c_str())) OpenScript(path);
            for (auto shader : ResourceProperties::Instance()->GetResourcePool<ResourceShader>(RESOURCE_TYPE::SHADER))
                if (ImGui::MenuItem(shader->GetAssetsFile().c_str())) OpenShader(shader->GetUUID());
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S", false, tab != nullptr)) Save(activePath);
        if (ImGui::MenuItem("Save All", "Ctrl+Shift+S")) SaveAll();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit", tab != nullptr)) {
        EditMenu(tab->editor);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        ViewMenu();
        ImGui::EndMenu();
    }
    bool scripts = ImGui::BeginMenu("Scripts");
    mark("ScriptsMenu");
    if (scripts) {
        ScriptsMenu(tab && tab->IsScript());
        ImGui::EndMenu();
    }
    ImGui::EndMenuBar();
}

void WindowCodeEditor::DrawTabs()
{
    std::string selected, close;
    if (ImGui::BeginTabBar("Documents", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll)) {
        for (auto& [path, tab] : tabs) {
            const bool dirty = tab.Dirty(path);
            const auto title = Projects::utf8(Projects::fromUtf8(path).filename()) + "###" + path;
            ImGuiTabItemFlags flags = dirty ? ImGuiTabItemFlags_UnsavedDocument : 0;
            if (focus == path) flags |= ImGuiTabItemFlags_SetSelected;
            bool keep = true;
            if (ImGui::BeginTabItem(title.c_str(), &keep, flags)) {
                selected = path;
                if (focus == path) focus.clear();
                ImGui::EndTabItem();
            }
            if (!keep) {
                if (dirty) {
                    closing = path;
                    pendingClose = Close::Tab;
                }
                else
                    close = path;
            }
        }
        ImGui::EndTabBar();
    }
    if (!close.empty()) {
        tabs.erase(close);
        if (selected == close) selected.clear();
    }
    if (activePath != selected) {
        activePath = selected;
        if (!selected.empty()) tabs.at(selected).editor.SetFocus();
        description.clear();
    }
}

void WindowCodeEditor::DrawSource(Tab& tab, float height)
{
    auto& editor = tab.editor;
    if (editor.GetPalette() != palette) editor.SetPalette(palette);
    editor.SetShowMiniMapEnabled(minimap);
    editor.SetWordWrapEnabled(wordWrap);
    editor.SetShowWhitespacesEnabled(showWhitespace);
    if (tab.IsScript()) {
        static const Json empty = Json::array();
        const auto& marks = status.at("requested") == project().version() ? status.at("diagnostics") : empty;
        if (tab.markers != marks) {
            tab.markers = marks;
            editor.ClearSquiggles();
            for (const auto& item : marks) {
                if (item.value("path", "") != activePath) continue;
                size_t l = item.value("line", 1) - 1, c = item.value("column", 1) - 1;
                editor.AddSquiggle({l, c}, {l, std::max(c + 1, size_t(item.value("endColumn", 1) - 1))}, 1,
                                   item.at("severity") == "Error" ? IM_COL32(255, 87, 67, 255)
                                                                  : IM_COL32(255, 192, 60, 255),
                                   item.value("message", ""));
            }
        }
    }

    ImGui::PushID(activePath.c_str());
    editor.Render("TextEditor", {0, height});
    mark("Source");
    mark(("Line/" + std::to_string(editor.GetMainCursorPosition().line + 1)).c_str());
    ImGui::PopID();
    if (tab.IsScript() && ImGui::IsItemVisible()) DrawSuggestions(editor);
    if (tab.modified) {
        tab.modified = false;
        auto text = editor.GetText();
        if (tab.IsScript()) {
            auto& p = project();
            if (Report(p.edit(activePath, tab.revision, std::move(text))))
                tab.revision = p.buffers().at(activePath).revision;
        }
        else
            tab.shaderDirty = text != tab.savedText;
        description.clear();
    }
}

void WindowCodeEditor::Update()
{
    ImGui::SetNextWindowSize({860, 680}, ImGuiCond_FirstUseEver);
    if (!focus.empty()) {
        ImGui::SetNextWindowCollapsed(false);
        ImGui::SetNextWindowFocus();
    }
    ImGuiWindowFlags flags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoScrollbar;
    if (Dirty()) flags |= ImGuiWindowFlags_UnsavedDocument;
    if (!BeginWindow(flags)) {
        ImGui::End();
        return;
    }

    DrawTabs();
    Tab* tab = activePath.empty() ? nullptr : &tabs.at(activePath);
    if (tab && tab->IsScript() && project().buffers().contains(activePath)) SyncScript(activePath, *tab);
    MenuBar(tab);
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) SaveAll();
    if (tab && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S)) Save(activePath);

    // Compile and Save All can refresh the project and remove a deleted file.
    if (tab && tab->IsScript() && !project().buffers().contains(activePath)) tab = nullptr;
    const bool script = tab && tab->IsScript();
    if (script) {
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Space)) command = Language::Complete;
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Space))
                command = Language::Signature;
            if (ImGui::IsKeyChordPressed(ImGuiKey_F12)) command = Language::Definition;
            if (ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiKey_F12)) command = Language::References;
        }
        if (command) {
            Query(*command);
            command.reset();
            SyncScript(activePath, *tab);
        }
        if (project().buffers().at(activePath).conflict) {
            ImGui::TextColored({1, .62f, .34f, 1}, "Disk changed. Copy local edits or reload from disk.");
            if (ImGui::SmallButton("Reload and discard local edits")) {
                closing = activePath;
                pendingClose = Close::Tab;
            }
        }
    }

    if (tab) {
        auto& editor = tab->editor;
        auto pos = editor.GetCurrentCursorPosition();
        ImGui::Text("%6zu/%-6zu %6zu lines  | %s | %s | %s | %s%s", pos.line + 1, pos.index + 1, editor.GetLineCount(),
                    editor.IsOverwriteEnabled() ? "Ovr" : "Ins", editor.CanUndo() ? "Und" : " ",
                    editor.GetLanguageName().c_str(), activePath.c_str(),
                    script && !GameTime::IsStopped() ? "   Changes apply on next Play" : "");
        mark(script ? "ActiveScript" : "ActiveShader");
        if (tab->saveError)
            ImGui::TextColored({1, 0, 0, 1}, "Save failed. Check Console.");
        else if (tab->compilationError)
            ImGui::TextColored({1, 0, 0, 1}, "Compilation error. Check Console.");
    }

    DrawPanes(tab);
    ImGui::End();
}

void WindowCodeEditor::DrawPanes(Tab* tab)
{
    // Keep a grip even at zero height. A small dock must not overwrite the user's preferred split.
    const float grip = 7.0f;
    const float available = ImGui::GetContentRegionAvail().y - grip;
    const float limit = std::max(0.0f, available - 3 * ImGui::GetTextLineHeight());
    const float bottom = std::min(resultsHeight, limit);
    const float source = std::max(1.0f, available - bottom);
    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0);
    if (tab)
        DrawSource(*tab, source);
    else
        ImGui::Dummy({0, source});
    ImGui::InvisibleButton("##ResizeResults", {std::max(1.0f, ImGui::GetContentRegionAvail().x), grip});
    mark("ResultsGrip");
    bool active = ImGui::IsItemActive(), hover = ImGui::IsItemHovered();
    if (active || hover) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (ImGui::IsItemActivated()) dragStartHeight = bottom;
    if (active) {
        const float delta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0).y;
        resultsHeight = std::clamp(dragStartHeight - delta, 0.0f, limit);
    }
    auto lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
    auto color = active ? ImGuiCol_SeparatorActive : hover ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator;
    ImGui::GetWindowDrawList()->AddLine({lo.x, lo.y + grip * .5f}, {hi.x, lo.y + grip * .5f}, ImGui::GetColorU32(color),
                                        active || hover ? 3.0f : 1.0f);
    ImGui::PopStyleVar();
    if (bottom > 0) DrawResults();
}

void WindowCodeEditor::Navigate(const Json& item)
{
    if (!item.contains("path")) return;
    OpenScript(item.at("path"), item.value("line", 1), item.value("column", 1));
}

void WindowCodeEditor::DrawRow(const Json& item)
{
    if (item.contains("signature")) {
        ImGui::TextWrapped("%s", item.at("signature").get<std::string>().c_str());
        return;
    }
    auto path = item.value("path", "");
    auto text = path + " (" + std::to_string(item.value("line", 1)) + ", " + std::to_string(item.value("column", 1)) +
                ")  " + item.value("severity", "") + " " + item.value("code", "") + " " + item.value("message", "");
    if (ImGui::Selectable(text.c_str())) Navigate(item);
    if (item.contains("code")) mark(item.value("code", "").c_str());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text.c_str());
}

void WindowCodeEditor::DrawResults()
{
    if (ImGui::BeginChild("Results", {0, 0}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
        if (!notice.empty()) ImGui::TextColored({1, .55f, .34f, 1}, "%s", notice.c_str());
        if (!description.empty()) ImGui::TextWrapped("%s", description.c_str());
        if (ImGui::BeginTabBar("Diagnostics")) {
            if (ImGui::BeginTabItem("Problems")) {
                int i = 0;
                for (auto& d : status.at("diagnostics")) {
                    ImGui::PushID(++i);
                    DrawRow(d);
                    ImGui::PopID();
                }
                for (auto& m : Scripts::messages)
                    if (m.at("op") == "fault") {
                        ImGui::PushID(++i);
                        auto& info = m.at("value");
                        ImGui::TextWrapped("%s / %s / %s / %s", m.value("id", "").c_str(), m.value("key", "").c_str(),
                                           info.value("phase", "").c_str(), info.value("message", "").c_str());
                        for (auto& f : info.at("frames")) DrawRow(f);
                        ImGui::PopID();
                    }
                ImGui::EndTabItem();
            }
            const auto select = showLocations ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
            showLocations = false;
            if (ImGui::BeginTabItem("Locations", nullptr, select)) {
                int i = 0;
                for (auto& item : results) {
                    ImGui::PushID(++i);
                    DrawRow(item);
                    ImGui::PopID();
                }
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("API")) {
                DrawApi();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::EndChild();
    mark("Results");
}

void WindowCodeEditor::DrawApi()
{
    if (api.empty()) {
        try {
            api = project().api().at("types");
        } catch (const std::exception& e) {
            notice = e.what();
            return;
        }
    }
    ImGui::InputTextWithHint("##api", "Type or member", &apiFilter);
    for (auto& [type, info] : api.items()) {
        if (!apiFilter.empty() && type.find(apiFilter) == std::string::npos &&
            info.dump().find(apiFilter) == std::string::npos)
            continue;
        if (!ImGui::TreeNode(type.c_str())) continue;
        if (info.at("usage").is_string()) ImGui::TextWrapped("%s", info.at("usage").get<std::string>().c_str());
        if (info.at("values").is_object()) {
            ImGui::TextWrapped("%s", info.at("values").dump().c_str());
        } else {
            for (auto& member : info.at("members")) {
                ImGui::TextUnformatted(member.value("signature", "").c_str());
                if (member.at("usage").is_string())
                    ImGui::TextDisabled("%s", member.at("usage").get<std::string>().c_str());
            }
        }
        ImGui::TreePop();
    }
}

void WindowCodeEditor::Query(Language action)
{
    const auto& path = activePath;
    auto& editor = tabs.at(path).editor;
    auto pos = editor.GetMainCursorPosition();
    auto r = project().language(action, path, pos.line, pos.index, renameTo);
    if (!r.ok) {
        Report(r);
        return;
    }
    notice.clear();
    switch (action) {
    case Language::Complete:
        choices = r.data;
        if (choices.empty())
            description = "No suggestions";
        else
            ImGui::OpenPopup("Members");
        break;
    case Language::Signature:
        description = r.data.get<std::string>();
        break;
    case Language::Definition:
    case Language::References:
        results = r.data;
        if (results.empty())
            description = "No locations found";
        else if (results[0].contains("signature"))
            description = results[0].at("signature").get<std::string>();
        else {
            description = std::to_string(results.size()) + " match(es) in Locations";
            showLocations = action == Language::References;
            Navigate(results[0]);
        }
        break;
    case Language::Rename:
        for (auto& [p, _] : r.data.items()) OpenScript(p);
        break;
    default:
        break;
    }
}

void WindowCodeEditor::DrawSuggestions(TextEditor& e)
{
    if (!ImGui::IsPopupOpen("Members")) return;
    // Keyboard completion should stay next to the caret even if the mouse is on another monitor.
    const auto viewport = ImGui::GetWindowViewport();
    const auto size = ImVec2(470, 215);
    auto caret = e.DocPos2ScreenPos(e.GetMainCursorPosition());
    const auto pad = ImGui::GetStyle().WindowPadding;
    caret.x = std::max(viewport->WorkPos.x,
                       std::min(caret.x, viewport->WorkPos.x + viewport->WorkSize.x - size.x - 2 * pad.x));
    caret.y += ImGui::GetTextLineHeight();
    if (caret.y + size.y + 2 * pad.y > viewport->WorkPos.y + viewport->WorkSize.y)
        caret.y = std::max(viewport->WorkPos.y, caret.y - size.y - 2 * pad.y - ImGui::GetTextLineHeight());
    ImGui::SetNextWindowPos(caret, ImGuiCond_Appearing);
    if (ImGui::BeginPopup("Members")) {
        ImGui::BeginChild("Suggestions", size);
        int i = 0;
        for (auto& choice : choices) {
            ImGui::PushID(i++);
            if (ImGui::Selectable(choice.value("signature", "").c_str())) {
                auto pos = e.GetMainCursorPosition();
                auto count = choice.value("replace", size_t(0));
                if (pos.index >= count)
                    e.ReplaceSectionText({pos.line, pos.index - count}, pos, choice.value("name", ""));
                ImGui::CloseCurrentPopup();
                e.SetFocus();
            }
            mark(("Choice/" + choice.value("name", "")).c_str());
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::EndPopup();
    }
}

void WindowCodeEditor::NewBehaviour(const std::string& folder)
{
    notice.clear();
    origin.clear();
    destination = folder + "/NewBehaviour.cs";
    request = "Create";
}

void WindowCodeEditor::DeleteScript(const std::string& path)
{
    const auto& files = project().buffers();
    if (!files.contains(path)) return;
    notice.clear();
    origin = path;
    deleteRevision = files.at(path).revision;
    request = "Delete";
}

void WindowCodeEditor::AssetDialog()
{
    auto& p = project();
    ImGui::OpenPopup("Script asset");
    if (ImGui::BeginPopupModal("Script asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("%s %s", request.c_str(), origin.c_str());
        if (request != "Delete") {
            ImGui::TextUnformatted("Project path including .cs");
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(390);
            // Start typing over NewBehaviour without losing the folder or .cs.
            ImGui::InputText("##path", &destination, ImGuiInputTextFlags_CallbackAlways,
                [](ImGuiInputTextCallbackData* data) {
                    const std::string_view path(data->Buf, data->BufTextLen);
                    if (data->EventActivated && path.ends_with("/NewBehaviour.cs")) {
                        data->SelectionStart = static_cast<int>(path.find_last_of('/') + 1);
                        data->SelectionEnd = data->CursorPos = data->BufTextLen - 3;
                    }
                    return 0;
                });
        }
        if (!notice.empty()) ImGui::TextWrapped("%s", notice.c_str());
        bool close = ImGui::Button("Cancel");
        ImGui::SameLine();
        if (ImGui::Button(request.c_str())) {
            auto r = request == "Delete" ? p.remove(origin, deleteRevision) : p.create(destination);
            if (Report(r)) {
                if (!origin.empty()) tabs.erase(origin);
                if (request != "Delete") OpenScript(destination);
                close = true;
            }
        }
        mark("ConfirmAsset");
        if (close) {
            request.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void WindowCodeEditor::CloseDialog()
{
    const bool single = pendingClose == Close::Tab;
    if (single && !tabs.contains(closing)) {
        pendingClose = Close::None;
        return;
    }
    ImGui::OpenPopup("Unsaved code changes");
    if (!ImGui::BeginPopupModal("Unsaved code changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::Text("Save changes to %s?", single ? closing.c_str() : "all edited files");
    if (!notice.empty()) ImGui::TextWrapped("%s", notice.c_str());
    const bool cancel = ImGui::Button("Cancel");
    mark("CancelClose");
    ImGui::SameLine();
    const bool save = ImGui::Button("Save");
    mark("SaveClose");
    ImGui::SameLine();
    const bool discard = ImGui::Button("Discard");
    mark("DiscardClose");

    bool close = save || discard;
    if (close && single) {
        auto& tab = tabs.at(closing);
        if (save)
            close = Save(closing);
        else if (tab.IsScript())
            close = DiscardScript(closing);
        if (close) tabs.erase(closing);
    }
    else if (close) {
        if (save) close = SaveAll();
        if (close && pendingClose == Close::Exit) {
            allowQuit = true;
            app.StopEngine();
        }
        else if (close) {
            if (discard) {
                // Reload can erase a script that was deleted on disk.
                std::vector<std::string> paths;
                for (const auto& [path, doc] : project().buffers())
                    if (doc.dirty()) paths.push_back(path);
                for (const auto& path : paths) {
                    if (!DiscardScript(path)) {
                        close = false;
                        break;
                    }
                }
            }
            if (close) {
                tabs.clear();
                enabled = false;
            }
        }
    }
    if (cancel || close) {
        closing.clear();
        pendingClose = Close::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void WindowCodeEditor::Dialogs()
{
    // Both the title-bar X and the main View menu toggle Window::enabled.
    if (!enabled && wasEnabled && Dirty() && pendingClose == Close::None) {
        enabled = true;
        pendingClose = Close::Window;
    }
    if (!request.empty())
        AssetDialog();
    else if (pendingClose != Close::None)
        CloseDialog();
    wasEnabled = enabled;
}
