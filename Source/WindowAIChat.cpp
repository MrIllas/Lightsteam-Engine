#define IMGUI_DEFINE_MATH_OPERATORS
#include "WindowAIChat.h"
#include "EditorTheme.h"
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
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

    bool matches(const Ember::Conversation& chat, const std::string& search)
    {
        auto contains = [&](const char* text) { return ImStristr(text, nullptr, search.c_str(), nullptr) != nullptr; };
        return search.empty() || contains(chat.label()) || std::ranges::any_of(chat.turns, [&](const auto& turn) {
            return contains(turn.messages.user.c_str()) || contains(turn.messages.assistant.c_str());
        });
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
    chats.create();
    search.clear();
    focus = true;
}

void WindowAIChat::DrawOptions()
{
    if (ImGui::MenuItem("New chat")) NewChat();
    if (ImGui::MenuItem("Configure Ember")) configure();
}

void WindowAIChat::ChatMenu(int id)
{
    auto* chat = chats.find(id);
    if (!chat) return;
    if (ImGui::MenuItem(chat->pinned ? "Unpin" : "Pin")) chat->pinned = !chat->pinned;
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
        if (ImGui::Button("Delete")) {
            chats.remove(editing);
            ImGui::CloseCurrentPopup();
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
            ellipsis(chat.label(), start + ImVec2(.45f * em, (side - em) / 2), width - em, ImGuiCol_Text);
            if (chat.job) ImGui::GetWindowDrawList()->AddCircleFilled(start + ImVec2(width - em * .3f, side / 2),
                em * .17f, ImGui::GetColorU32(ImGuiCol_TextLink));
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

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.6f);
    const auto title = start + ImVec2(side + em * .5f, (height - ImGui::GetFontSize()) / 2);
    ellipsis(chats.current().label(), title, width - side - em, ImGuiCol_Text);
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy({width, height});
    ImGui::Separator();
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
    const float pageHeight = ImMax(1.f, room.y - height - gap);
    ImGui::PushID(chat.id);
    EmberTranscript::Selection selection;
    if (ImGui::BeginChild("Transcript", {0, pageHeight})) {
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
        int index = 0;
        for (const auto& turn : chat.turns) {
            transcript.Message(index++, true, turn.messages.user);
            transcript.Message(index++, false, turn.messages.assistant, &turn);
            if (!turn.error.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Warning);
                ImGui::TextWrapped("%s", turn.error.c_str());
                ImGui::PopStyleColor();
                if (!problem && &turn == &chat.turns.back() && ImGui::Button("Retry")) {
                    if (chats.send(true)) scroll = true;
                }
            }
        }
        selection = transcript.End();
        if (chat.job) {
            const auto elapsed = std::chrono::steady_clock::now() - chat.turns.back().started;
            ImGui::TextDisabled("Generating... %.1fs", std::chrono::duration<double>(elapsed).count());
        }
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
        if (scroll || atBottom) {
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
        const auto action = composer.Draw(ai, chat, height, !problem, std::exchange(focus, false));
        if (action == EmberComposer::Action::Send && chats.send()) focus = scroll = true;
        if (action == EmberComposer::Action::Stop) chats.stop();
    }
    ImGui::PopID();
}

void WindowAIChat::DrawChat()
{
    chats.sync();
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
        DrawConversation();
    } else ImGui::PopStyleVar();
    ImGui::EndChild();
}
