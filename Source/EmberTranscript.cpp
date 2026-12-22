#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberTranscript.h"
#include "Docs.h"
#include "GameConfig.h"
#include "EmberChat.h"
#include "EmberMedia.h"
#include "Graphics.h"
#include <SDL3/SDL.h>
#include <map>
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <string_view>
#include <vector>

namespace
{
    using View = std::string_view;
    enum Style { Normal, Bold, Italic, Link, Checked, Unchecked, InlineCode, Bullet, Keyword, Quoted, Comment, Number };
    struct Run
    {
        size_t first, last;
        ImVec2 pos;
        float size, width;
        Style style;
        ImFont* font;
        View target{};
    };
    struct Card
    {
        View language;
        float top, bottom;
        size_t first, last;
    };

    struct Picture
    {
        Graphics::Handle texture = 0;
        ImVec2 size{};
        int used = 0;
        std::filesystem::file_time_type modified{};
    };
    std::map<std::filesystem::path, Picture> pictures;

    Picture* localImage(const std::string& document, View target, bool manual)
    {
        namespace fs = std::filesystem;
        if (target.empty() || target.find_first_of(":\\") != View::npos) return nullptr;
        try {
            const auto relative = Ember::native(std::string(target));
            if (relative.is_absolute() || !Ember::imageFile(std::string(target))) return nullptr;
            const auto root = manual ? GameFiles::binaries() / "Resources/Docs" : fs::path("Assets");
            auto base = document.empty() ? root : Ember::native(document).parent_path();
            if (manual) base = root / base;
            const auto path = fs::canonical(!manual && relative.begin()->wstring() == L"Assets" ? relative : base / relative);
            const auto inside = path.lexically_relative(fs::canonical(root));
            if (inside.empty() || *inside.begin() == ".." || !fs::is_regular_file(path)) return nullptr;
            const int frame = ImGui::GetFrameCount();
            const auto modified = fs::last_write_time(path);
            if (!pictures.contains(path) && pictures.size() >= 32) {
                auto oldest = std::ranges::min_element(pictures, {}, [](const auto& item) { return item.second.used; });
                if (oldest->second.used == frame) return nullptr;
                Graphics::destroy(oldest->second.texture);
                pictures.erase(oldest);
            }
            auto& image = pictures[path];
            if (image.used != frame && image.modified != modified) {
                auto pixels = Ember::picture(path, 1024);
                Graphics::destroy(image.texture);
                image.texture = Graphics::createTexture(pixels.width, pixels.height, pixels.rgba.data());
                image.size = {float(pixels.width), float(pixels.height)};
                image.modified = modified;
            }
            image.used = frame;
            return image.texture ? &image : nullptr;
        } catch (const std::exception&) { return nullptr; }
    }

    View trim(View text)
    {
        auto first = text.find_first_not_of(" \t\r");
        return first == View::npos ? View{} : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
    }

    std::vector<View> cells(View row)
    {
        row = trim(row);
        if (row.starts_with('|')) row.remove_prefix(1);
        if (row.ends_with('|')) row.remove_suffix(1);
        std::vector<View> result;
        while (!row.empty()) {
            auto end = row.find('|');
            result.push_back(trim(row.substr(0, end)));
            if (end == View::npos) break;
            row.remove_prefix(end + 1);
        }
        return result;
    }

    // The paint, hit-test and copy paths all index the same unwrapped, visible UTF-8 text.
    struct Layout
    {
        std::string plain;
        std::vector<Run> runs;
        std::vector<Card> cards;
        std::vector<ImRect> borders;
        struct Image { Graphics::Handle texture; ImVec2 size; float top; };
        std::vector<Image> images;
        float height = 0, widest = 0;
        const float em = ImGui::GetFontSize(), pad = em * .85f;

        void tableRow(const std::vector<View>& row, float width, bool header)
        {
            auto* font = ImGui::GetFont();
            const float column = width / row.size();
            float bottom = height + 1.7f * em;
            const auto start = borders.size();
            for (size_t i = 0; i < row.size(); ++i) {
                const float x = column * i;
                borders.emplace_back(x, height, x + column, height);
                auto cell = row[i];
                float y = height + .25f * em;
                while (!cell.empty()) {
                    auto end = ImFontCalcWordWrapPositionEx(font, em, cell.data(), cell.data()+cell.size(),
                        ImMax(1.f, column - em), ImDrawTextFlags_WrapKeepBlanks);
                    size_t length = end - cell.data();
                    if (!length) length = ImTextCountUtf8BytesFromChar(cell.data(), cell.data()+cell.size());
                    const auto first = plain.size();
                    plain += cell.substr(0, length);
                    const float w = ImGui::CalcTextSize(cell.data(), cell.data()+length).x;
                    runs.push_back({first, plain.size(), {x + .4f * em, y}, em, w, header ? Bold : Normal, font});
                    cell.remove_prefix(length);
                    y += 1.2f * em;
                }
                bottom = ImMax(bottom, y + .25f * em);
                plain += i + 1 == row.size() ? '\n' : '\t';
            }
            for (auto i = start; i < borders.size(); ++i) borders[i].Max.y = bottom;
            height = bottom;
        }

        Layout(View source, float width, bool literal, ImFont* codeFont, const std::string& document, EmberTranscript& view)
        {
            const bool manual = bool(view.openPage);
            const auto length = source.size();
            bool code = false;
            while (!source.empty())
            {
                const auto n = source.find('\n');
                auto line = source.substr(0, n);
                if (view.scrollTo != View::npos && view.scrollTo < length-source.size()+line.size()+1) {
                    ImGui::SetScrollY(ImGui::GetCursorPosY()+height-em*.5f);
                    view.scrollTo = View::npos;
                }
                source.remove_prefix(n == View::npos ? source.size() : n + 1);
                if (line.ends_with('\r')) line.remove_suffix(1);
                const auto start = line.find_first_not_of(" \t");
                auto trimmed = start == View::npos ? View{} : line.substr(start);
                if (!literal && trimmed.starts_with("```"))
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

                if (!literal && !code && line.contains('|')) {
                    const auto next = source.find('\n');
                    auto separator = cells(source.substr(0, next));
                    auto header = cells(line);
                    if (header.size() >= 2 && separator.size() == header.size() &&
                        std::ranges::all_of(separator, [](View cell) {
                            if (cell.starts_with(':')) cell.remove_prefix(1);
                            if (cell.ends_with(':')) cell.remove_suffix(1);
                            return cell.size() >= 3 && cell.find_first_not_of('-') == View::npos;
                        })) {
                        source.remove_prefix(next == View::npos ? source.size() : next + 1);
                        tableRow(header, width, true);
                        while (!source.empty()) {
                            const auto end = source.find('\n');
                            auto row = cells(source.substr(0, end));
                            if (row.size() != header.size()) break;
                            if (view.scrollTo != View::npos && view.scrollTo <= length-source.size()+ImMin(end,source.size())) {
                                ImGui::SetScrollY(ImGui::GetCursorPosY()+height-em*.5f);
                                view.scrollTo = View::npos;
                            }
                            tableRow(row, width, false);
                            source.remove_prefix(end == View::npos ? source.size() : end + 1);
                        }
                        height += .5f * em;
                        continue;
                    }
                }
                if (!literal && !code && trimmed.starts_with("![") && trimmed.ends_with(')')) {
                    auto at = trimmed.find("](");
                    if (at != View::npos) {
                        auto url = trimmed.substr(at+2, trimmed.size()-at-3);
                        if (auto* image = localImage(document, url, manual)) {
                            auto size = image->size * ImMin(1.f, width / image->size.x);
                            images.push_back({image->texture, size, height});
                            height += size.y + .5f * em;
                            plain += trimmed.substr(2, at-2);
                            plain += '\n';
                            continue;
                        }
                    }
                }
                float size = code && codeFont ? em * .88f : em, indent = 0;
                bool heading = false;
                const auto hashes = line.find_first_not_of('#');
                if (!literal && !code && hashes >= 1 && hashes <= 6 && line[hashes] == ' ') {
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
                if (code) {
                    constexpr View words=" using namespace for while class if else return private public static void float int bool double const auto string var def import from let function struct new override true false null this ";
                    while (!line.empty()) {
                        size_t n=1;
                        Style style=Normal;
                        if (line.starts_with("//") || line.starts_with("#")) { style=Comment; n=line.size(); }
                        else if (line[0]=='"' || line[0]=='\'') {
                            style=Quoted;
                            while (n<line.size()) {
                                char c=line[n++];
                                if (c==line[0]) break;
                                if (c=='\\' && n<line.size()) ++n;
                            }
                        } else if (std::isalnum((unsigned char)line[0]) || line[0]=='_') {
                            while (n<line.size() && (std::isalnum((unsigned char)line[n]) || line[n]=='_')) ++n;
                            if (std::isdigit((unsigned char)line[0])) style=Number;
                            else if (words.contains(" "+std::string(line.substr(0,n))+" ")) style=Keyword;
                        } else while (n<line.size() && (line[n]&0xc0)==0x80) ++n;
                        add(line.substr(0,n),style);
                        line.remove_prefix(n);
                    }
                } else if (literal) add(line, Normal);
                else {
                    if (trimmed.starts_with("- ") || trimmed.starts_with("* ") || trimmed.starts_with("+ ")) {
                        const auto body = trimmed.substr(2);
                        const bool checked = body.starts_with("[x] ") || body.starts_with("[X] ");
                        const bool task = checked || body.starts_with("[ ] ");
                        const auto prefix = start + (task ? 6 : 2);
                        add(line.substr(0, prefix), task ? (checked ? Checked : Unchecked) : Bullet);
                        line.remove_prefix(prefix);
                        indent = ImGui::CalcTextSize(plain.data() + first).x;
                    }
                    else if (auto i = trimmed.find_first_not_of("0123456789");
                             i > 0 && i < trimmed.size() && trimmed.substr(i).starts_with(". "))
                        indent = ImGui::CalcTextSize(line.data(), trimmed.data() + i + 2).x;
                    const Style normal = heading ? Bold : Normal;
                    while (!line.empty()) {
                        const auto i = line.find_first_of("`*_[");
                        if (i == View::npos) { add(line, normal); break; }
                        add(line.substr(0, i), normal);
                        line.remove_prefix(i);
                        if (line.front() == '[') {
                            auto middle = line.find("](");
                            auto end = middle == View::npos ? View::npos : line.find(')', middle+2);
                            if (middle > 1 && end != View::npos) {
                                auto url = line.substr(middle+2, end-middle-2);
                                if (manual || url.starts_with("https://") || url.starts_with("http://")) {
                                    add(line.substr(1, middle-1), Link);
                                    runs.back().target = url;
                                    line.remove_prefix(end+1);
                                    continue;
                                }
                            }
                        } else {
                            const bool bold = line.starts_with("**") || line.starts_with("__");
                            const auto marker = line.substr(0, bold ? 2 : 1);
                            const auto end = line.find(marker, marker.size());
                            if (end != View::npos && end > marker.size()) {
                                add(line.substr(marker.size(), end-marker.size()),
                                    bold ? Bold : marker == "`" ? InlineCode : Italic);
                                line.remove_prefix(end + marker.size());
                                continue;
                            }
                        }
                        add(line.substr(0,1), normal);
                        line.remove_prefix(1);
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
                        runs.push_back({at, stop, {x, height}, size, w, runs[part].style, font, runs[part].target});
                        x += w;
                        at = stop;
                        if (at == runs[part].last) ++part;
                    }
                    widest = ImMax(widest, x);
                    height += step;
                }
                runs.erase(runs.begin() + span, runs.begin() + count);
                if (first == plain.size()) height += code || literal ? step : em * .65f;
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

void EmberTranscript::ClearImages()
{
    for (auto& [path, image] : pictures) Graphics::destroy(image.texture);
    pictures.clear();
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

void EmberTranscript::Message(int index, bool user, const std::string& text, const Ember::Turn* reply, const std::string& document)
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
    const bool literal = user || (!document.empty() && Ember::extension(document) == ".txt");
    Layout layout(text, ImMax(1.f, (user ? width * .86f : width) - 2*pad), literal, codeFont, document, *this);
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
    for (const auto& cell : layout.borders)
        draw->AddRect(base + cell.Min, base + cell.Max, ImGui::GetColorU32(ImGuiCol_Border));
    for (const auto& image : layout.images) {
        const auto pos = base + ImVec2(0, image.top);
        draw->AddImage(Graphics::uiTexture(image.texture), pos, pos + image.size);
    }
    int id = 0;
    for (const auto& card : layout.cards) {
        const auto a = base + ImVec2(0, card.top);
        const auto b = base + ImVec2(width, card.bottom);
        if (!ImGui::IsRectVisible(a,b)) continue;
        draw->AddRectFilled(a,b, surface, em);
        draw->AddRect(a,b, ImGui::GetColorU32(ImGuiCol_Border), em);
        if (width > button + 4 * em) {
            draw->PushClipRect(a, {b.x - button - (save && width>10*em?4.25f:.5f)*em, b.y}, true);
            draw->AddText(a + ImVec2(.8f,.68f)*em, ImGui::GetColorU32(ImGuiCol_TextDisabled), "</>");
            draw->AddText(a + ImVec2(3,.68f)*em, foreground, card.language.data(), card.language.data()+card.language.size());
            draw->PopClipRect();
        }
        copyButton(++id, {b.x - button - .4f*em, a.y + .35f*em},
            View(layout.plain).substr(card.first, card.last - card.first));
        if (save && width>10*em) {
            ImGui::PushID(id);
            ImGui::SetCursorScreenPos({b.x-button-4*em,a.y+.36f*em});
            if (ImGui::SmallButton("Save")) save(card.language,View(layout.plain).substr(card.first,card.last-card.first));
            ImGui::SetItemTooltip("Save to Vault");
            ImGui::PopID();
        }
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
    const auto folded = highlight.empty() ? std::string{} : Docs::fold(layout.plain);
    for (const auto& run : layout.runs) {
        const auto p = base + run.pos;
        const auto q = p + ImVec2(run.width, run.size);
        if (!ImGui::IsRectVisible(p,q)) continue;
        if (run.style == InlineCode) draw->AddRectFilled(p-ImVec2(2,1), q+ImVec2(2,1), surface, 3);
        if (!highlight.empty() || (selected == index && first < last && first < run.last && last > run.first)) {
            auto x = [&](size_t i) {
                const auto to = std::clamp(i, run.first, run.last);
                return p.x + run.font->CalcTextSizeA(run.size, FLT_MAX, 0, data+run.first, data+to).x;
            };
            for (auto& term : highlight) {
                if (term.empty()) continue;
                const auto start = run.first > term.size() ? run.first-term.size() : 0;
                auto span = View(folded).substr(start,run.last-start+term.size());
                for (auto at=span.find(term); at!=View::npos; at=span.find(term,at+term.size()))
                    draw->AddRectFilled({x(start+at),p.y},{x(start+at+term.size()),q.y},IM_COL32(232,166,45,95));
            }
            if (selected == index && first < last && first < run.last && last > run.first)
                draw->AddRectFilled({x(first),p.y}, {x(last),q.y}, ImGui::GetColorU32(ImGuiCol_TextSelectedBg));
        }
        if (run.style == Checked || run.style == Unchecked) {
            const ImVec2 box(q.x - em * 1.25f, p.y);
            draw->AddRect(box, box + ImVec2(em, em), foreground, 2);
            if (run.style == Checked) ImGui::RenderCheckMark(draw, box, foreground, em);
        }
        else if (run.style == Bullet) draw->AddCircleFilled({q.x - ImMin(run.width * .55f, em * .45f),
            p.y + em * .5f}, em * .115f, foreground);
        else {
            const auto ink = run.style==Link || run.style==Keyword || run.style==InlineCode ? ImGui::GetColorU32(ImGuiCol_TextLink) :
                run.style==Quoted ? IM_COL32(202,144,82,255) : run.style==Number ? IM_COL32(125,154,214,255) :
                run.style==Comment ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : foreground;
            if (run.style == Link) {
                draw->AddLine({p.x, q.y}, q, ink);
                if (ImGui::IsItemHovered() && ImGui::IsMouseHoveringRect(p,q)) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    const std::string url(run.target);
                    ImGui::SetTooltip("%s", url.c_str());
                    if (ImGui::IsItemDeactivated() && !ImGui::IsMouseDragPastThreshold(0)) {
                        if (openPage && !url.starts_with("https://") && !url.starts_with("http://")) openPage(url);
                        else SDL_OpenURL(url.c_str());
                    }
                }
            }
            const int startVertex = draw->VtxBuffer.Size;
            draw->AddText(run.font, run.size, p, ink, data+run.first, data+run.last);
            if (run.style == Italic) {
                for (int i = startVertex; i < draw->VtxBuffer.Size; ++i) {
                    auto& pos = draw->VtxBuffer[i].pos;
                    pos.x += (q.y - pos.y) * .2f;
                }
            }
            if (run.style == Bold)
                draw->AddText(run.font, run.size, p + ImVec2(1,0), ink, data+run.first, data+run.last);
        }
    }
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy(bounds);
    ImGui::PopID();
}

EmberTranscript::Selection EmberTranscript::End(bool chatActions)
{
    Selection result;
    if (showActions) {
        ImGui::OpenPopup("##quote");
        showActions = false;
    }
    if (ImGui::BeginPopup("##quote")) {
        bool copy = ImGui::SmallButton("Copy") || ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C);
        if (chatActions) {
            const bool wide = ImGui::GetWindowViewport()->WorkSize.x > 20 * ImGui::GetFontSize();
            if (wide) ImGui::SameLine();
            if (ImGui::SmallButton("Add to Chat")) result.action = Action::Add;
            if (wide) ImGui::SameLine();
            if (ImGui::SmallButton(openPage ? "Ask Ember" : "Ask in Side Chat")) result.action = Action::Side;
        }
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
