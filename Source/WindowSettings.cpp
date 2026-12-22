#include "WindowSettings.h"
#include <algorithm>

WindowSettings::Setting WindowSettings::Toggle(const char* label, bool& value, std::function<void()> changed)
{
    return {label, [&value, changed] {
        if (ImGui::Checkbox("##value", &value)) changed();
    }};
}

void WindowSettings::OpenCategory(const char* label)
{
    for (int i = 0; i < int(categories.size()); ++i)
        if (strcmp(categories[i].label, label) == 0) selected = i;
    enabled = focus = true;
}

bool WindowSettings::Matches(const char* text) const
{
    return !search[0] || ImStristr(text, nullptr, search, nullptr) != nullptr;
}

void WindowSettings::Update()
{
    ImGui::SetNextWindowSize({820, 560}, ImGuiCond_FirstUseEver);
    if (focus) ImGui::SetNextWindowFocus();
    if (BeginWindow(ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
        DrawSettings();
    ImGui::End();
}

void WindowSettings::DrawSettings()
{
    const float width = ImGui::GetContentRegionAvail().x;
    const float font = ImGui::GetFontSize();
    const float searchWidth = ImMin(width, 21 * font);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + width - searchWidth);
    ImGui::SetNextItemWidth(searchWidth);
    const bool changed = ImGui::InputTextWithHint("##search", "Search settings", search, sizeof(search),
        ImGuiInputTextFlags_EscapeClearsAll);
    if (focus)
    {
        // An active InputText owns an edit buffer that would restore the previous query.
        focus = false;
        search[0] = 0;
        if (auto* state = ImGui::GetInputTextState(ImGui::GetID("##search")))
            state->ReloadUserBufAndMoveToEnd();
    }
    ImGui::Separator();
    if (!DrawStatus()) return;

    // Searching has its own selection. Clearing the query restores the previous page.
    int& current = search[0] ? filtered : selected;
    if (changed && search[0])
    {
        // Prefer a category name over a keyword on another page (e.g. the Ember theme).
        current = -1;
        for (int i = 0; i < int(categories.size()); ++i)
            if (ImStricmp(search, categories[i].label) == 0 ||
                (categories[i].group && ImStricmp(search, categories[i].group) == 0)) { current = i; break; }
    }
    auto matchesCategory = [&](const Category& page) {
        return Matches(page.label) || (page.group && Matches(page.group));
    };
    auto matchesSetting = [&](const Setting& row) { return Matches(row.label) || Matches(row.keywords); };

    const float maxSidebar = ImMax(1.0f, width * 0.45f);
    ImGui::SetNextWindowSizeConstraints({ImMin(8 * font, maxSidebar), 0}, {maxSidebar, FLT_MAX});
    // Hide ImGui's inner resize stroke. The divider below draws both resize states.
    ImGui::PushStyleColor(ImGuiCol_SeparatorHovered, 0);
    ImGui::PushStyleColor(ImGuiCol_SeparatorActive, 0);
    const bool visible = ImGui::BeginChild("Categories", {12 * font, 0}, ImGuiChildFlags_ResizeX);
    ImGui::PopStyleColor(2);
    if (visible)
    {
        const char* group = nullptr;
        bool expanded = true;
        for (int i = 0; i < int(categories.size()); ++i)
        {
            const auto& page = categories[i];
            if (!matchesCategory(page) && !std::any_of(page.settings.begin(), page.settings.end(), matchesSetting))
                continue;
            if (current < 0) current = i;
            if (page.group != group)
            {
                group = page.group;
                expanded = true;
                if (group)
                {
                    if (search[0]) ImGui::SetNextItemOpen(true);
                    ImGui::PushID(search[0] ? "Filtered" : "All");
                    expanded = ImGui::TreeNodeEx(group, ImGuiTreeNodeFlags_DefaultOpen |
                        ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth);
                    ImGui::PopID();
                }
            }
            if (!expanded) continue;
            if (group) ImGui::Indent();
            if (ImGui::Selectable(page.label, i == current)) current = i;
            if (group) ImGui::Unindent();
        }
    }
    const auto* sidebar = ImGui::GetCurrentWindow();
    const ImGuiCol color = sidebar->ResizeBorderHeld >= 0 ? ImGuiCol_SeparatorActive :
        sidebar->ResizeBorderHovered >= 0 ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator;
    ImGui::EndChild();
    // Keep the entire divider outside the sidebar's row highlights.
    const ImVec2 edge = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddRectFilled({edge.x, ImGui::GetItemRectMin().y},
        {edge.x + 2.0f, edge.y}, ImGui::GetColorU32(color));
    ImGui::SameLine();
    if (current < 0)
    {
        ImGui::TextDisabled("No matching settings");
        return;
    }

    const auto& page = categories[current];
    ImGui::PushID(search[0] ? "Results" : "Settings");
    if (changed && search[0]) ImGui::SetNextWindowScroll({-1, 0});
    if (ImGui::BeginChild(page.label, {}, ImGuiChildFlags_AlwaysUseWindowPadding))
    {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.35f);
        ImGui::TextUnformatted(page.label);
        ImGui::PopFont();
        ImGui::Spacing();
        const float available = ImGui::GetContentRegionAvail().x;
        const float offset = ImMin(17 * font, available * 0.44f);
        ImGui::BeginDisabled(!PageEnabled(page));
        for (const auto& row : page.settings)
        {
            if (!matchesCategory(page) && !matchesSetting(row)) continue;
            ImGui::PushID(row.label);
            if (!row.fullWidth)
            {
                const float start = ImGui::GetCursorPosX();
                if (available > 23 * font && ImGui::CalcTextSize(row.label).x < offset)
                {
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(row.label);
                    ImGui::SameLine(start + offset);
                }
                else ImGui::TextWrapped("%s", row.label);
            }
            ImGui::PushItemWidth(-1);
            row.draw();
            ImGui::PopItemWidth();
            ImGui::PopID();
        }
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
    ImGui::PopID();
}
