#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberTranscript.h"
#include "EmberChat.h"
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <string_view>
#include <vector>

namespace
{
    using View = std::string_view;
    enum Style { Normal, Bold, InlineCode, Bullet };
    struct Run
    {
        size_t first, last;
        ImVec2 pos;
        float size, width;
        Style style;
        ImFont* font;
    };
    struct Card
    {
        View language;
        float top, bottom;
        size_t first, last;
    };

    // The paint, hit-test and copy paths all index the same unwrapped, visible UTF-8 text.
    struct Layout
    {
        std::string plain;
        std::vector<Run> runs;
        std::vector<Card> cards;
        float height = 0, widest = 0;
        const float em = ImGui::GetFontSize(), pad = em * .85f;

        Layout(View source, float width, bool user, ImFont* codeFont)
        {
            bool code = false;
            while (!source.empty())
            {
                const auto n = source.find('\n');
                auto line = source.substr(0, n);
                source.remove_prefix(n == View::npos ? source.size() : n + 1);
                if (line.ends_with('\r')) line.remove_suffix(1);
                const auto start = line.find_first_not_of(" \t");
                auto trimmed = start == View::npos ? View{} : line.substr(start);
                if (!user && trimmed.starts_with("```"))
                {
                    if (!code) {
                        trimmed.remove_prefix(3);
                        if (!trimmed.empty() && trimmed[0] == ' ') trimmed.remove_prefix(1);
                        cards.push_back({trimmed.empty() ? View("Plain text") : trimmed, height, 0, plain.size(), 0});
                        height += 2 * pad + em;
                    }
                    else closeCard();
                    code = !code;
                    continue;
                }

                float size = code && codeFont ? em * .88f : em, indent = 0;
                bool heading = false;
                const auto hashes = line.find_first_not_of('#');
                if (!user && !code && hashes >= 1 && hashes <= 6 && line[hashes] == ' ') {
                    size *= hashes == 1 ? 1.4f : hashes == 2 ? 1.25f : 1.1f;
                    line.remove_prefix(hashes + 1);
                    heading = true;
                    if (height) height += em * .4f;
                }
                auto* font = code && codeFont ? codeFont : ImGui::GetFont();
                const auto first = plain.size();
                const auto span = runs.size();
                auto add = [&](View content, Style style) {
                    if (content.empty()) return;
                    const auto from = plain.size();
                    plain += content;
                    runs.push_back({from, plain.size(), {}, size, 0, style, font});
                };
                if (code || user) add(line, Normal);
                else {
                    if (trimmed.starts_with("- ") || trimmed.starts_with("* ") || trimmed.starts_with("+ ")) {
                        add(line.substr(0, start + 2), Bullet);
                        line.remove_prefix(start + 2);
                        indent = ImGui::CalcTextSize(plain.data() + first).x;
                    }
                    else if (auto i = trimmed.find_first_not_of("0123456789");
                             i > 0 && i < trimmed.size() && trimmed.substr(i).starts_with(". "))
                        indent = ImGui::CalcTextSize(line.data(), trimmed.data() + i + 2).x;
                    const Style normal = heading ? Bold : Normal;
                    while (!line.empty()) {
                        const auto i = line.find_first_of("`*_");
                        if (i == View::npos) { add(line, normal); break; }
                        const auto marker = line.substr(i, line[i] == '`' ? 1 : 2);
                        const auto end = marker == "`" || marker == "**" || marker == "__" ?
                            line.find(marker, i + marker.size()) : View::npos;
                        if (end == View::npos) { add(line.substr(0, i + 1), normal); line.remove_prefix(i + 1); continue; }
                        add(line.substr(0, i), normal);
                        add(line.substr(i + marker.size(), end - i - marker.size()), marker == "`" ? InlineCode : Bold);
                        line.remove_prefix(end + marker.size());
                    }
                }
                // Split style spans at visual wraps, preserving actual line breaks for copying.
                const float inset = code ? pad : 0;
                const float step = size + em * (code ? .24f : .38f);
                size_t at = first, part = span;
                const size_t count = runs.size();
                while (at < plain.size()) {
                    float x = inset + (at == first ? 0 : ImMin(indent, width / 2));
                    const char* base = plain.data();
                    size_t end = ImFontCalcWordWrapPositionEx(font, size, base + at,
                        base + plain.size(), ImMax(1.f, width - x - inset), ImDrawTextFlags_WrapKeepBlanks) - base;
                    if (end <= at) end = at + ImMax(1, ImTextCountUtf8BytesFromChar(base + at, base + plain.size()));
                    while (at < end && part < count) {
                        const auto stop = ImMin(end, runs[part].last);
                        const float w = font->CalcTextSizeA(size, FLT_MAX, 0, base + at, base + stop).x;
                        runs.push_back({at, stop, {x, height}, size, w, runs[part].style, font});
                        x += w;
                        at = stop;
                        if (at == runs[part].last) ++part;
                    }
                    widest = ImMax(widest, x);
                    height += step;
                }
                runs.erase(runs.begin() + span, runs.begin() + count);
                if (first == plain.size()) height += code || user ? step : em * .65f;
                plain += '\n';
            }
            if (code) closeCard();
        }

        void closeCard()
        {
            auto& card = cards.back();
            card.bottom = height + pad;
            card.last = plain.size();
            if (card.last > card.first) --card.last;
            height = card.bottom + pad;
        }

        size_t hit(ImVec2 point) const
        {
            for (size_t i = 0; i < runs.size(); ++i) {
                const auto& run = runs[i];
                if (point.y > run.pos.y + run.size * 1.25f) continue;
                if (point.y < run.pos.y || point.x <= run.pos.x) return run.first;
                if (point.x > run.pos.x + run.width) {
                    if (i + 1 == runs.size() || runs[i + 1].pos.y != run.pos.y) return run.last;
                    continue;
                }
                const char* at = nullptr;
                run.font->CalcTextSizeA(run.size, point.x - run.pos.x, 0,
                    plain.data() + run.first, plain.data() + run.last, &at);
                return at - plain.data();
            }
            return plain.empty() ? 0 : plain.size() - 1;
        }
    };

    void copyButton(int id, ImVec2 pos, View value)
    {
        const float s = ImGui::GetFrameHeight();
        ImGui::PushID(id);
        ImGui::SetCursorScreenPos(pos);
        if (ImGui::InvisibleButton("##copy", {s, s})) {
            ImGui::SetClipboardText(std::string(value).c_str());
            ImGui::GetStateStorage()->SetFloat(ImGui::GetItemID(), float(ImGui::GetTime()) + 1.f);
        }
        auto* draw = ImGui::GetWindowDrawList();
        const bool copied = ImGui::GetStateStorage()->GetFloat(ImGui::GetItemID()) > ImGui::GetTime();
        const bool hover = ImGui::IsItemHovered();
        const auto color = ImGui::GetColorU32(hover ? ImGuiCol_Text : ImGuiCol_TextDisabled);
        if (hover) draw->AddRectFilled(pos, pos + ImVec2(s,s), ImGui::GetColorU32(ImGuiCol_ButtonHovered), 4);
        ImGui::SetItemTooltip("%s", copied ? "Copied" : "Copy");
        if (copied) ImGui::RenderCheckMark(draw, pos + ImVec2(s,s) * .2f, color, s * .6f);
        else {
            draw->AddRect(pos + ImVec2(.36f,.20f)*s, pos + ImVec2(.77f,.64f)*s, color, 2);
            draw->AddRect(pos + ImVec2(.22f,.36f)*s, pos + ImVec2(.63f,.80f)*s, color, 2);
        }
        ImGui::PopID();
    }
}

void EmberTranscript::Reset()
{
    selected = -1;
    anchor = caret = 0;
    showActions = false;
    selection.clear();
}

void EmberTranscript::Begin()
{
    if (!ImGui::IsPopupOpen("##quote") && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) Reset();
}

void EmberTranscript::Message(int index, bool user, const std::string& text, const Ember::Turn* reply)
{
    if (text.empty()) {
        if (reply && reply->elapsedMs >= 0) {
            ImGui::TextDisabled("%s", reply->summary().c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", reply->details().c_str());
        }
        return;
    }
    const float em = ImGui::GetFontSize(), button = ImGui::GetFrameHeight();
    const float pad = user ? em * .86f : 0;
    const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
    Layout layout(text, ImMax(1.f, (user ? width * .86f : width) - 2*pad), user, codeFont);
    const auto start = ImGui::GetCursorScreenPos();
    const ImVec2 area(user ? ImMin(width, layout.widest + 2*pad) : width, ImMax(1.f, layout.height + 2*pad));
    const auto origin = start + ImVec2(width - area.x, 0);
    const auto base = origin + ImVec2(pad, pad);
    const ImVec2 bounds(width, area.y + button + .4f*em);
    if (!ImGui::IsRectVisible(bounds) && selected != index) { ImGui::Dummy(bounds); return; }

    ImGui::PushID(index);
    auto* draw = ImGui::GetWindowDrawList();
    const ImU32 foreground = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 surface = ImGui::GetColorU32(ImLerp(ImGui::GetStyleColorVec4(ImGuiCol_WindowBg),
        ImGui::GetStyleColorVec4(ImGuiCol_Text), .065f));
    if (user) draw->AddRectFilled(origin, origin + area, ImGui::GetColorU32(ImGuiCol_Button), em * 1.2f);
    int id = 0;
    for (const auto& card : layout.cards) {
        const auto a = base + ImVec2(0, card.top);
        const auto b = base + ImVec2(width, card.bottom);
        if (!ImGui::IsRectVisible(a,b)) continue;
        draw->AddRectFilled(a,b, surface, em);
        draw->AddRect(a,b, ImGui::GetColorU32(ImGuiCol_Border), em);
        if (width > button + 4 * em) {
            draw->PushClipRect(a, {b.x - button - .5f*em, b.y}, true);
            draw->AddText(a + ImVec2(.8f,.68f)*em, ImGui::GetColorU32(ImGuiCol_TextDisabled), "</>");
            draw->AddText(a + ImVec2(3,.68f)*em, foreground, card.language.data(), card.language.data()+card.language.size());
            draw->PopClipRect();
        }
        copyButton(++id, {b.x - button - .4f*em, a.y + .35f*em},
            View(layout.plain).substr(card.first, card.last - card.first));
    }
    copyButton(0, {user ? start.x + width - button : start.x, start.y + area.y}, text);
    if (reply && reply->elapsedMs >= 0 && width > button + em) {
        const auto label = reply->summary();
        const auto at = start + ImVec2(button + em * .35f, area.y);
        const auto room = ImVec2(width - button - em * .35f, button);
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(room);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", reply->details().c_str());
        ImGui::PushFont(nullptr, em * .9f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::RenderTextEllipsis(draw, at + ImVec2(0, (button - ImGui::GetFontSize()) / 2),
            at + room, at.x + room.x, label.c_str(), nullptr, nullptr);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("##message", area);
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
    if (ImGui::IsItemActive()) {
        const auto mouse = ImGui::GetMousePos();
        caret = layout.hit(mouse - base);
        if (ImGui::IsItemActivated()) { selected = index; anchor = caret; }
        if (mouse.y < draw->GetClipRectMin().y || mouse.y > draw->GetClipRectMax().y)
            ImGui::SetScrollY(ImGui::GetScrollY() + (mouse.y < draw->GetClipRectMin().y ? -em : em));
    }
    const size_t first = ImMin(anchor, caret), last = ImMax(anchor, caret);
    if (selected == index && ImGui::IsItemDeactivated() && first < last && last <= layout.plain.size()) {
        selection = layout.plain.substr(first, last - first);
        showActions = true;
    }
    const auto* data = layout.plain.data();
    for (const auto& run : layout.runs) {
        const auto p = base + run.pos;
        const auto q = p + ImVec2(run.width, run.size);
        if (!ImGui::IsRectVisible(p,q)) continue;
        if (run.style == InlineCode) draw->AddRectFilled(p-ImVec2(2,1), q+ImVec2(2,1), surface, 3);
        if (selected == index && first < last && first < run.last && last > run.first) {
            auto x = [&](size_t i) {
                const auto to = std::clamp(i, run.first, run.last);
                return p.x + run.font->CalcTextSizeA(run.size, FLT_MAX, 0, data+run.first, data+to).x;
            };
            draw->AddRectFilled({x(first),p.y}, {x(last),q.y}, ImGui::GetColorU32(ImGuiCol_TextSelectedBg));
        }
        if (run.style == Bullet) draw->AddCircleFilled({q.x - ImMin(run.width * .55f, em * .45f),
            p.y + em * .5f}, em * .115f, foreground);
        else {
            const auto ink = run.style == InlineCode ? ImGui::GetColorU32(ImGuiCol_TextLink) : foreground;
            draw->AddText(run.font, run.size, p, ink, data+run.first, data+run.last);
            if (run.style == Bold)
                draw->AddText(run.font, run.size, p + ImVec2(1,0), ink, data+run.first, data+run.last);
        }
    }
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy(bounds);
    ImGui::PopID();
}

EmberTranscript::Selection EmberTranscript::End()
{
    Selection result;
    if (showActions) {
        ImGui::OpenPopup("##quote");
        showActions = false;
    }
    if (ImGui::BeginPopup("##quote")) {
        bool copy = ImGui::SmallButton("Copy") || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C);
        const bool wide = ImGui::GetWindowViewport()->WorkSize.x > 20 * ImGui::GetFontSize();
        if (wide) ImGui::SameLine();
        if (ImGui::SmallButton("Add to Chat")) result.action = Action::Add;
        if (wide) ImGui::SameLine();
        if (ImGui::SmallButton("Ask in Side Chat")) result.action = Action::Side;
        if (copy || result.action != Action::None || selection.empty()) {
            if (copy) ImGui::SetClipboardText(selection.c_str());
            if (result.action != Action::None) result.text = selection;
            ImGui::CloseCurrentPopup();
            Reset();
        }
        ImGui::EndPopup();
    } else if (!selection.empty() && ImGui::IsWindowFocused() && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C)) {
        ImGui::SetClipboardText(selection.c_str());
    }
    return result;
}
