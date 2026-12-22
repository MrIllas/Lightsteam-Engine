#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberComposer.h"
#include "ModuleAI.h"
#include "EmberProtocol.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>
#include <format>

using namespace Ember;

namespace
{
    struct Layout
    {
        float font = ImGui::GetFontSize();
        float inset = ImTrunc(font * .8f);
        float button = ImMax(ImGui::GetFrameHeight(), ImTrunc(font * 1.8f));
        float footer = ImTrunc(inset * .65f);
        float chrome = inset + footer * 2 + button;
    };

    bool SendButton(ImVec2 pos, float size, bool busy, bool ready)
    {
        ImGui::SetCursorScreenPos(pos);
        ImGui::BeginDisabled(!busy && !ready);
        const bool pressed = ImGui::InvisibleButton(busy ? "##stop" : "##send", {size, size}, ImGuiButtonFlags_EnableNav);
        const auto center = pos + ImVec2(size, size) * .5f;
        auto* draw = ImGui::GetWindowDrawList();
        auto fill = ImGui::IsItemHovered() ? ImGuiCol_TextLink : ImGuiCol_Text;
        draw->AddCircleFilled(center, size * .5f, ImGui::GetColorU32(fill));
        const auto ink = ImGui::GetColorU32(ImGuiCol_WindowBg);
        const float r = size * .2f;
        if (busy) {
            draw->AddRectFilled(center - ImVec2(r, r), center + ImVec2(r, r), ink, 2.f);
        } else {
            const auto tip = center - ImVec2(0, r);
            const float stroke = ImMax(1.5f, size * .06f);
            draw->AddLine(tip, center + ImVec2(0, r), ink, stroke);
            draw->AddLine(tip, center - ImVec2(r, 0), ink, stroke);
            draw->AddLine(tip, center + ImVec2(r, 0), ink, stroke);
        }
        ImGui::SetItemTooltip("%s", busy ? "Stop generating" : "Send (Enter)   New line (Shift+Enter)");
        ImGui::EndDisabled();
        return pressed;
    }
}

float EmberComposer::Height(const std::string& draft, float width, float maxHeight) const
{
    // Measure the visible prefix with the same wrapping rules as InputTextMultiline.
    const Layout ui;
    const float wrap = ImMax(1.f, width - 2 * ui.inset - ImGui::GetStyle().ScrollbarSize);
    const char* p = draft.data();
    const char* end = p + draft.size();
    int lines = 1;
    while (p < end && lines < 8) {
        p = ImFontCalcWordWrapPositionEx(ImGui::GetFont(), ui.font, p, end, wrap, ImDrawTextFlags_WrapKeepBlanks);
        if (p == end) break;
        if (*p == '\n') ++p;
        ++lines;
    }
    return ImMax(ui.chrome + ui.font, ImMin(maxHeight, ui.chrome + ui.font * lines));
}

namespace
{
    std::string EffortLabel(std::string value)
    {
        if (value.empty()) return "Default";
        if (value == "none") return "Off";
        if (value == "xhigh") return "Extra high";
        if (value[0] >= 'a' && value[0] <= 'z') value[0] -= 'a' - 'A';
        return value;
    }

    void Label(const std::string& text, ImVec2 pos, float width, ImGuiCol color)
    {
        if (width <= 0) return;
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(color));
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, pos + ImVec2(width, ImGui::GetFontSize()),
            pos.x + width, text.data(), text.data() + text.size(), nullptr);
        ImGui::PopStyleColor();
    }

    bool ChoiceRow(const std::string& id, const std::string& text, bool selected, const std::string& badge = {})
    {
        const float em = ImGui::GetFontSize();
        const float height = ImGui::GetFrameHeight();
        const float width = ImGui::GetContentRegionAvail().x;
        const auto pos = ImGui::GetCursorScreenPos() + ImVec2(.25f * em, (height - em) / 2);
        const bool pressed = ImGui::Selectable(id.c_str(), false, ImGuiSelectableFlags_NoAutoClosePopups, {0, height});
        auto* draw = ImGui::GetWindowDrawList();
        const float limit = width - 2 * em;
        if (selected) ImGui::RenderCheckMark(draw, pos + ImVec2(limit + .25f * em, .1f * em),
            ImGui::GetColorU32(ImGuiCol_Text), .85f * em);
        Label(text, pos, limit, ImGuiCol_Text);
        if (!badge.empty()) {
            const float x = ImGui::CalcTextSize(text.c_str()).x + .75f * em;
            ImGui::PushFont(nullptr, em * .82f);
            const float w = ImGui::CalcTextSize(badge.c_str()).x;
            if (x + w + .3f * em < limit) {
                draw->AddRectFilled(pos + ImVec2(x - .25f * em, 0), pos + ImVec2(x + w + .25f * em, em),
                    ImGui::GetColorU32(ImGuiCol_TextLink, .16f), .22f * em);
                draw->AddText(pos + ImVec2(x, .08f * em), ImGui::GetColorU32(ImGuiCol_TextLink), badge.c_str());
            }
            ImGui::PopFont();
        }
        return pressed;
    }

    void Totals(const Conversation& chat, uint64_t capacity, ImVec2 start, float width)
    {
        if (chat.turns.size() <= (chat.busy() ? 1u : 0u) || width < ImGui::GetFontSize()) return;
        const auto time = std::format("{:.1f}s", chat.elapsedMs / 1000.);
        const auto count = chat.tokens ? tokenCount(*chat.tokens) + (chat.partialUsage ? "+ tokens" : " tokens") : "";
        std::string text = count.empty() ? time : count + " | " + time;
        const bool context = capacity && chat.lastContext;
        auto percent = context ? std::format("{:.1f}%", 100. * *chat.lastContext / capacity) : "";
        if (context && ImGui::CalcTextSize((text + " | " + percent + " context").c_str()).x <= width)
            text += " | " + percent + " context";
        else if (context && ImGui::CalcTextSize((text + " | " + percent).c_str()).x <= width)
            text += " | " + percent;
        if (!count.empty() && ImGui::CalcTextSize(text.c_str()).x > width) text = count;
        if (ImGui::CalcTextSize(text.c_str()).x > width) text = "Usage";
        ImGui::SetCursorScreenPos(start);
        ImGui::Dummy({ImMin(width, ImGui::CalcTextSize(text.c_str()).x), ImGui::GetFontSize()});
        Label(text, start, width, ImGuiCol_TextDisabled);
        if (ImGui::BeginItemTooltip()) {
            ImGui::TextUnformatted("Conversation");
            ImGui::Separator();
            ImGui::Text("Generation time  %s", time.c_str());
            if (chat.tokens) ImGui::Text("Reported tokens  %s", tokenCount(*chat.tokens).c_str());
            if (context) ImGui::Text("Last context  %s / %s (%s)", tokenCount(*chat.lastContext).c_str(),
                tokenCount(capacity).c_str(), percent.c_str());
            if (chat.partialUsage) ImGui::TextDisabled("Some requests did not report complete usage.");
            ImGui::EndTooltip();
        }
    }
}

bool EmberComposer::ModelList(const ModuleAI& ai, Profile& choice)
{
    bool any = false;
    bool clicked = false;
    const auto matches = [&](const std::string& value) {
        return filter.empty() || ImStristr(value.c_str(), nullptr, filter.c_str(), nullptr);
    };
    for (const auto& profile : ai.profiles()) {
        const std::string provider = providerName(profile.provider);
        const bool entireGroup = matches(profile.name) || matches(provider);
        bool heading = false;
        auto row = [&](const std::string& id, const ModelInfo& info) {
            if (!entireGroup && !matches(id) && !matches(info.name)) return;
            if (!heading) {
                if (any) ImGui::Spacing();
                heading = any = true;
                const auto name = ImStricmp(provider.c_str(), profile.name.c_str()) == 0
                    ? provider + (local(profile.provider) ? "" : " Account") : profile.name;
                const auto refresh = discoveries.find(profile.id);
                const bool pending = refresh != discoveries.end() && refresh->second.job;
                const float room = ImGui::GetContentRegionAvail().x;
                const auto pos = ImGui::GetCursorScreenPos();
                ImGui::Dummy({ImMax(1.f, room), ImGui::GetTextLineHeight()});
                Label(pending ? name + "   Refreshing..." : name, pos, room, ImGuiCol_TextDisabled);
                ImGui::SetItemTooltip("%s / %s", provider.c_str(), profile.name.c_str());
                if (refresh != discoveries.end() && !refresh->second.error.empty())
                    ImGui::TextWrapped("%s", refresh->second.error.c_str());
            }
            const auto& name = info.name.empty() ? id : info.name;
            bool selected = choice.id == profile.id && choice.model == id;
            if (ChoiceRow("##model/" + profile.id + "/" + id, id.empty() ? "No model selected" : name, selected, info.revision)) {
                choice = profile;
                choice.model = id;
                clicked = true;
            }
            if (ImGui::IsItemHovered() && !id.empty()) ImGui::SetTooltip("%s", info.description(id).c_str());
        };
        if ((!profile.models || profile.models->empty()) || (!profile.model.empty() && !profile.models->contains(profile.model)))
            row(profile.model, profile.modelInfo());
        if (profile.models)
            for (const auto& [id, info] : *profile.models) row(id, info);
    }
    if (!any) ImGui::TextDisabled("No matching models");
    return clicked;
}

bool EmberComposer::Picker(ModuleAI& ai, float width)
{
    for (auto& [id, refresh] : discoveries) {
        if (!refresh.job || !refresh.job->done()) continue;
        const auto& result = refresh.job->result();
        refresh.error = result.error;
        if (refresh.error.empty()) ai.rememberModels(refresh.source, std::make_shared<Models>(result.models));
        refresh.job.reset();
    }

    const auto* active = ai.active();
    const float em = ImGui::GetFontSize();
    const float height = ImGui::GetFrameHeight();
    const auto anchor = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(ai.profiles().empty());
    if (ImGui::InvisibleButton("##picker", {width, height}, ImGuiButtonFlags_EnableNav)) {
        filter.clear();
        error.clear();
        std::erase_if(discoveries, [](const auto& entry) { return !entry.second.job; });
        if (ai.enabled()) {
            for (const auto& profile : ai.profiles()) {
                if (!local(profile.provider) && !profile.hasKey) continue;
                auto& refresh = discoveries[profile.id];
                if (refresh.job && refresh.source.provider == profile.provider && refresh.source.endpoint == profile.endpoint)
                    continue; // Reopening while a refresh is pending reuses the same request.
                if (refresh.job) refresh.job->cancel();
                refresh = {profile, ai.discover(profile), {}};
                refresh.source.models.reset();
            }
        }
        ImGui::OpenPopup("##models");
    }
    auto* draw = ImGui::GetWindowDrawList();
    if (ImGui::IsItemHovered() || ImGui::IsPopupOpen("##models"))
        draw->AddRectFilled(anchor, anchor + ImVec2(width, height), ImGui::GetColorU32(ImGuiCol_ButtonHovered), em * .4f);
    const auto pos = anchor + ImVec2(.3f * em, (height - em) * .5f);
    float room = width - 1.65f * em;
    if (active && !active->model.empty() && !reasoningOptions(*active).empty()) {
        const auto level = EffortLabel(active->reasoning);
        const auto w = ImGui::CalcTextSize(level.c_str()).x;
        if (room > w + 3 * em) {
            draw->AddText(pos + ImVec2(room - w, 0), ImGui::GetColorU32(ImGuiCol_TextLink), level.c_str());
            room -= w + .55f * em;
        }
    }
    Label(!active ? "Select profile" : active->model.empty() ? active->name : active->modelName(), pos, room, ImGuiCol_Text);
    ImGui::RenderArrow(draw, anchor + ImVec2(width - em, (height - .7f * em) / 2),
        ImGui::GetColorU32(ImGuiCol_TextDisabled), ImGuiDir_Up, .7f);
    if (active && ImGui::IsItemHovered()) ImGui::SetTooltip("%s / %s\n%s", providerName(active->provider),
        active->name.c_str(), active->modelInfo().description(active->model).c_str());
    ImGui::EndDisabled();
    if (!ImGui::IsPopupOpen("##models")) return false;

    const auto* viewport = ImGui::GetWindowViewport();
    const float popupWidth = ImMin(em * 21, viewport->WorkSize.x - em);
    const float x = ImClamp(anchor.x + width - popupWidth, viewport->WorkPos.x + .5f * em,
        viewport->WorkPos.x + viewport->WorkSize.x - popupWidth - .5f * em);
    const float bottom = anchor.y - .35f * em;
    const float available = ImMax(4.f * em, bottom - viewport->WorkPos.y - .5f * em);
    ImGui::SetNextWindowPos({x, bottom}, ImGuiCond_Always, {0, 1});
    ImGui::SetNextWindowSizeConstraints({popupWidth, 0}, {popupWidth, available});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, em * .65f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ImTrunc(.75f * em), ImTrunc(.65f * em)));
    bool apply = false;
    if (ImGui::BeginPopup("##models", ImGuiWindowFlags_NoMove)) {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##filter", "Search models", &filter, ImGuiInputTextFlags_EscapeClearsAll);
        const float row = ImGui::GetFrameHeightWithSpacing();
        ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, ImClamp(available * .42f, row * 2, row * 8)});
        auto choice = active ? *active : Profile{};
        if (ImGui::BeginChild("Accounts", {0, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize))
            apply = ModelList(ai, choice);
        ImGui::EndChild();
        // Model discovery includes effort levels. Recompute them for the clicked
        // model immediately and retain the saved effort only when supported.
        const auto levels = choice.model.empty() ? std::vector<std::string>{} : reasoningOptions(choice);
        if (!std::ranges::contains(levels, choice.reasoning)) choice.reasoning.clear();
        bool close = levels.empty();
        if (!levels.empty()) {
            ImGui::Separator();
            ImGui::TextDisabled("Reasoning effort");
            auto level = [&](const std::string& value) {
                const auto& defaultLevel = choice.modelInfo().defaultEffort;
                auto label = EffortLabel(value);
                if (value.empty() && !defaultLevel.empty()) label += " (" + EffortLabel(defaultLevel) + ")";
                if (ChoiceRow("##effort/" + value, label, choice.reasoning == value)) {
                    choice.reasoning = value;
                    apply = close = true;
                }
            };
            level("");
            for (const auto& value : levels) level(value);
        }
        if (apply) {
            if (!supportsTemperature(choice)) choice.temperature = -1;
            error = ai.save(choice, {}, false, true);
            if (error.empty() && close) ImGui::CloseCurrentPopup();
        }
        if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
    return apply;
}

EmberComposer::Action EmberComposer::Draw(ModuleAI& ai, Conversation& chat, float height, bool canSend, bool focus, Chats* chats)
{
    auto& draft = chat.draft;
    const bool busy = chat.busy();
    const Layout ui;
    const auto pos = ImGui::GetCursorScreenPos();
    const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
    const auto end = pos + ImVec2(width, height);
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(pos, end, ImGui::GetColorU32(ImGuiCol_Button), ui.font * 1.1f);
    ImGui::BeginGroup();
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, 0));
    const auto top = pos + ImVec2(ui.inset, ui.inset);
    ImGui::SetCursorScreenPos(top);
    if (std::exchange(chat.addSkill,false)) {
        if (!draft.empty() && !std::isspace((unsigned char)draft.back())) draft+=" ";
        draft+="$";
        focus=true;
    }
    if (focus) {
        // A quotation can be inserted while the composer already owns keyboard focus.
        if (auto* input = ImGui::GetInputTextState(ImGui::GetID("##draft")))
            input->ReloadUserBufAndMoveToEnd();
        ImGui::SetKeyboardFocusHere();
    }
    const bool enter = mentions.draw("##draft",draft,
        {ImMax(1.f, width - 2 * ui.inset), ImMax(ui.font, height - ui.chrome)},ai.skills,&chat,chats);
    const bool ready = canSend && (!chat.attached.empty() || draft.find_first_not_of(" \t\r\n") != draft.npos);
    if (enter && (busy || !ready)) ImGui::SetKeyboardFocusHere(-1);
    if (draft.empty()) {
        draw->PushClipRect(pos, end, true);
        draw->AddText(top + ImVec2(2, 0), ImGui::GetColorU32(ImGuiCol_TextDisabled), "Ask Ember anything...");
        draw->PopClipRect();
    }
    if (ImGui::IsItemActive())
        draw->AddRect(pos, end, ImGui::GetColorU32(ImGuiCol_TextLink, .55f), ui.font * 1.1f);
    ImGui::PopStyleVar();

    const auto* active = ai.active();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    const auto button = end - ImVec2(ui.footer + ui.button, ui.footer + ui.button);
    const float y = button.y + (ui.button - ImGui::GetFrameHeight()) * .5f;
    const bool steering = busy && chat.task && !chat.image;
    const float sendWidth = steering && ready ? ui.button + ui.footer : 0;
    const float room = ImMax(0.f, button.x - pos.x - ui.inset - ui.footer - sendWidth);
    const char* model = !active ? "Select profile" : active->model.empty() ? active->name.c_str() : active->modelName().c_str();
    const float effort = active && !active->model.empty() && !reasoningOptions(*active).empty() ?
        ImGui::CalcTextSize(EffortLabel(active->reasoning).c_str()).x + .55f * ui.font : 0;
    const bool showUsage = chat.turns.size() > (busy ? 1u : 0u);
    const float reserve = showUsage && room >= 10 * ui.font ? 3.8f * ui.font : 0;
    const float pickerWidth = ImMin(room - reserve, ImMin(ui.font * 26, ImGui::CalcTextSize(model).x + effort + 1.8f * ui.font));
    if (showUsage) {
        ImGui::PushFont(nullptr, ui.font * .88f);
        Totals(chat, active ? active->modelInfo().contextWindow : 0,
            {top.x, button.y + (ui.button - ImGui::GetFontSize()) / 2}, room - pickerWidth - ui.footer);
        ImGui::PopFont();
    }
    bool applying = false;
    if (pickerWidth > 0) {
        ImGui::SetCursorScreenPos({button.x - sendWidth - ui.footer - pickerWidth, y});
        // Changing model switches chat IDs. Keep this popup scoped to the window.
        ImGui::PushOverrideID(ImGui::GetCurrentWindow()->ID);
        applying = Picker(ai, pickerWidth);
        ImGui::PopID();
    }
    const bool pressed = SendButton(button, ui.button, busy, ready);
    const bool steer = sendWidth > 0 && SendButton(button - ImVec2(sendWidth,0), ui.button, false, true);
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({width, height});
    ImGui::EndGroup();
    if (applying) return Action::None;
    if (steering && ready && (enter || steer)) return Action::Send;
    if (busy) return pressed ? Action::Stop : Action::None;
    return (enter || pressed) && ready ? Action::Send : Action::None;
}
