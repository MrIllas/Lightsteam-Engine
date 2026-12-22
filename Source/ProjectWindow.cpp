#define IMGUI_DEFINE_MATH_OPERATORS
#include "ProjectWindow.h"

#include "Globals.h"
#include "EditorLogo.h"
#include "ProjectCreation.h"
#include "ProjectRecycle.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <memory>

namespace fs = std::filesystem;

namespace
{
    constexpr ImU32 muted = IM_COL32(155, 158, 165, 255);
    constexpr ImU32 normal = IM_COL32(218, 220, 225, 255);
    constexpr ImU32 warning = IM_COL32(245, 184, 122, 255);
    constexpr ImU32 background = IM_COL32(31, 31, 32, 255);

    void configureStyle()
    {
        ImGui::StyleColorsDark();
        auto& style = ImGui::GetStyle();
        style.FontSizeBase = 16;
        style.WindowPadding = {16, 16};
        style.FramePadding = {8, 7};
        style.ItemSpacing = {6, 6};
        style.FrameRounding = 4;
        style.WindowRounding = 6;
        style.ChildRounding = 5;
        style.ChildBorderSize = 0;
        style.PopupRounding = 5;
        style.DisabledAlpha = 0.45f;
        auto& colors = style.Colors;
        colors[ImGuiCol_Text] = ImColor(normal);
        colors[ImGuiCol_TextDisabled] = ImColor(muted);
        colors[ImGuiCol_WindowBg] = ImColor(42, 42, 44);
        colors[ImGuiCol_ChildBg] = ImColor(background);
        colors[ImGuiCol_Button] = ImColor(70, 70, 73);
        colors[ImGuiCol_ButtonHovered] = ImColor(85, 86, 90);
        colors[ImGuiCol_ButtonActive] = ImColor(54, 80, 110);
        colors[ImGuiCol_FrameBg] = ImColor(26, 26, 28);
        colors[ImGuiCol_FrameBgHovered] = ImColor(34, 36, 41);
        colors[ImGuiCol_FrameBgActive] = ImColor(24, 26, 30);
        colors[ImGuiCol_TitleBg] = colors[ImGuiCol_TitleBgActive] = ImColor(18, 18, 20);
        colors[ImGuiCol_CheckMark] = ImColor(101, 175, 255);
        colors[ImGuiCol_ModalWindowDimBg] = ImColor(0, 0, 0, 145);
    }

    ImFont* loadFonts()
    {
        wchar_t windows[MAX_PATH]{};
        GetWindowsDirectoryW(windows, MAX_PATH);
        const auto fonts = fs::path(windows) / "Fonts";
        auto atlas = ImGui::GetIO().Fonts;
        auto load = [&](const char* file, bool merge = false) -> ImFont*
        {
            if (!fs::is_regular_file(fonts / file))
                return nullptr;

            ImFontConfig config;
            config.MergeMode = merge;
            config.Flags |= ImFontFlags_NoLoadError;
            return atlas->AddFontFromFileTTF(Projects::utf8(fonts / file).c_str(), 16, &config);
        };

        if (!load("segoeui.ttf"))
            atlas->AddFontDefault();
        load("segmdl2.ttf", true);
        return load("segoeuib.ttf");
    }

    Graphics::Handle uploadLogo(SDL_Surface* image)
    {
        if (!image)
            return 0;
        EditorLogo::Surface rgba(SDL_ConvertSurface(image, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
        return rgba ? Graphics::createTexture(rgba->w, rgba->h, rgba->pixels) : 0;
    }

    void logo(Graphics::Handle texture, ImVec2 pos, float size, bool disabled)
    {
        if (texture)
            ImGui::GetWindowDrawList()->AddImage(Graphics::uiTexture(texture), pos, pos + ImVec2(size, size),
                {0, 0}, {1, 1}, disabled ? IM_COL32(255, 255, 255, 110) : IM_COL32_WHITE);
    }

    bool actionButton(const char* label, const char* symbol, float width)
    {
        const auto pos = ImGui::GetCursorScreenPos();
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.64f, 0.5f));
        const bool pressed = ImGui::Button(label, {width, 34});
        ImGui::PopStyleVar();
        ImGui::GetWindowDrawList()->AddText(pos + ImVec2(9, 9), ImGui::GetColorU32(ImGuiCol_Text), symbol);
        return pressed;
    }

    std::string localTime(fs::file_time_type modified)
    {
        if (modified == fs::file_time_type::min())
            return "Missing Date";

        const auto clockTime = std::chrono::clock_cast<std::chrono::system_clock>(modified);
        const auto time = std::chrono::system_clock::to_time_t(clockTime);
        std::tm local{};
        if (localtime_s(&local, &time) != 0)
            return "Unknown Date";

        char buffer[32]{};
        std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local);
        return buffer;
    }

    using Selection = std::promise<std::string>;

    void SDLCALL browserResult(void* data, const char* const* files, int)
    {
        std::unique_ptr<Selection> result(static_cast<Selection*>(data));
        if (!files)
            result->set_exception(std::make_exception_ptr(std::runtime_error(SDL_GetError())));
        else
            result->set_value(*files ? *files : "");
    }
}

ProjectWindow::ProjectWindow(SDL_Window* window) : window(window)
{
    configureStyle();
    bold = loadFonts();
    if (auto icon = EditorLogo::load("logo.png"))
    {
        SDL_SetWindowIcon(window, icon.get());
        projectLogo = uploadLogo(icon.get());
    }
    wordmark = uploadLogo(EditorLogo::load("logotext.png").get());
    try
    {
        refresh();
    }
    catch (const std::exception& failure)
    {
        error = failure.what();
    }
}

void ProjectWindow::browse(bool importing)
{
    auto selection = std::make_unique<Selection>();
    browser = selection->get_future();
    if (importing)
    {
        static const SDL_DialogFileFilter filter{"Lightsteam project", "lightsteam"};
        SDL_ShowOpenFileDialog(browserResult, selection.release(), window, &filter, 1, nullptr, false);
    }
    else
    {
        SDL_ShowOpenFolderDialog(browserResult, selection.release(), window, path.c_str(), false);
    }
}

void ProjectWindow::handleBrowser()
{
    if (!browser.valid() || browser.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;

    try
    {
        const auto choice = browser.get();
        if (choice.empty())
            return;

        error.clear();
        if (pending == Action::None)
        {
            const auto directory = Projects::importProject(Projects::fromUtf8(choice));
            selectProject(directory);
        }
        else
        {
            path = choice;
            automaticPath = false;
        }
    }
    catch (const std::exception& failure)
    {
        error = failure.what();
    }
}

void ProjectWindow::edit(const fs::path& directory)
{
    try
    {
        const auto project = Projects::prepareEditor(directory);
        fs::current_path(directory);
        opened = project;
    }
    catch (const std::exception& failure)
    {
        error = failure.what();
    }
}

void ProjectWindow::projectFields()
{
    ImGui::TextUnformatted("Project Name");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();

    if (ImGui::InputText("##name", &name, ImGuiInputTextFlags_AutoSelectAll))
    {
        error.clear();
        if (automaticPath)
            path = Projects::utf8(parentFolder / Projects::fromUtf8(name));
    }

    if (pending == Action::Rename)
        return;

    ImGui::Spacing();
    ImGui::TextUnformatted("Project Path");
    constexpr float browseWidth = 94;
    ImGui::SetNextItemWidth(-browseWidth - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::InputText("##path", &path))
    {
        automaticPath = false;
        error.clear();
    }
    ImGui::SameLine();
    if (ImGui::Button("Browse", {browseWidth, 0}))
        browse(false);
}

void ProjectWindow::refresh(fs::path selection)
{
    entries = Projects::list();
    scrollToSelection = !selection.empty();
    selected = -1;
    for (int i = 0; i < int(entries.size()); ++i)
    {
        if (_wcsicmp(entries[i].root.c_str(), selection.c_str()) == 0)
            selected = i;
    }
}

void ProjectWindow::selectProject(const fs::path& directory)
{
    Projects::remember(directory);
    refresh(directory);
}

const char* ProjectWindow::dialogTitle() const
{
    switch (pending)
    {
    case Action::Create:        return "Create New Project";
    case Action::Rename:        return "Rename Project";
    case Action::Duplicate:     return "Duplicate Project";
    case Action::Delete:        return "Delete Project";
    case Action::RemoveMissing: return "Remove Missing Projects";
    default:                    return "";
    }
}

void ProjectWindow::show(Action action)
{
    error.clear();
    recycleFolder = false;
    includeVault = true;
    automaticPath = action == Action::Create || action == Action::Duplicate;
    if (action == Action::Create)
        name = "New Game Project";
    else if (action == Action::Duplicate)
        name = entries[selected].name + " Copy";
    else if (action == Action::Rename)
        name = entries[selected].name;

    if (automaticPath)
    {
        try
        {
            parentFolder = Projects::defaultDirectory();
            path = Projects::utf8(parentFolder / Projects::fromUtf8(name));
        }
        catch (const std::exception&)
        {
            automaticPath = false;
            path.clear();
            error = "Documents is unavailable. Choose a project folder with Browse.";
        }
    }

    pending = action;
}

void ProjectWindow::confirm()
{
    error.clear();
    switch (pending)
    {
    case Action::Create:
    {
        const auto directory = Projects::create(Projects::fromUtf8(path), name);
        selectProject(directory);
        edit(directory);
        break;
    }
    case Action::Rename:
    {
        const auto directory = entries[selected].root;
        Projects::renameProject(directory, name);
        refresh(directory);
        break;
    }
    case Action::Duplicate:
    {
        const auto directory = Projects::duplicate(entries[selected].root, Projects::fromUtf8(path), name, includeVault);
        selectProject(directory);
        break;
    }
    case Action::Delete:
        if (recycleFolder)
            Projects::recycle(entries[selected].root);
        Projects::forget(entries[selected].root);
        refresh();
        break;
    case Action::RemoveMissing:
        Projects::removeMissing();
        refresh();
        break;
    case Action::None:
        break;
    }
}

void ProjectWindow::dialog()
{
    if (pending == Action::None)
        return;

    if (!ImGui::IsPopupOpen(dialogTitle()))
        ImGui::OpenPopup(dialogTitle());

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({526, 0});
    bool open = true;
    bool confirmed = false;
    const auto flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::BeginPopupModal(dialogTitle(), &open, flags))
    {
        ImGui::BeginDisabled(browser.valid());
        const char* button = "Create";
        if (pending == Action::Delete)
        {
            const auto& entry = entries[selected];
            button = "Delete";
            ImGui::TextWrapped("Remove \"%s\" from the project list?", entry.name.c_str());
            ImGui::TextWrapped("%s", Projects::utf8(entry.root).c_str());
            ImGui::Spacing();
            if (entry.available())
                ImGui::Checkbox("Also move the entire project folder to the Recycle Bin", &recycleFolder);
        }
        else if (pending == Action::RemoveMissing)
        {
            button = "Remove Missing";
            ImGui::TextWrapped("Remove all missing projects from the list? Files on disk will be kept.");
        }
        else
        {
            projectFields();
            if (pending == Action::Rename)
                button = "Rename";
            if (pending == Action::Duplicate) {
                button = "Duplicate";
                ImGui::Checkbox("Include Ember's Vault", &includeVault);
                if (includeVault) ImGui::TextWrapped("Sharing this copy also shares chat history and files.");
            }
        }

        if (!error.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(252, 186, 138, 255));
            ImGui::TextWrapped("%s", error.c_str());
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::Spacing();
        const float width = 134;
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 2 * width - 18) * 0.5f);
        if (ImGui::Button(button, {width, 34}))
        {
            try
            {
                confirm();
                confirmed = true;
                open = false;
            }
            catch (const std::exception& failure)
            {
                error = failure.what();
            }
        }

        ImGui::SameLine(0, 18);
        if (ImGui::Button("Cancel", {width, 34}) || (!browser.valid() && ImGui::IsKeyPressed(ImGuiKey_Escape)))
            open = false;
        ImGui::EndDisabled();
        if (!open)
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    else
    {
        open = false;
    }

    if (!open)
    {
        if (!confirmed)
            error.clear();
        pending = Action::None;
    }
}

void ProjectWindow::row(int index)
{
    const auto& entry = entries[index];
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 size(ImGui::GetContentRegionAvail().x, 74);
    ImGui::PushID(index);
    if (ImGui::InvisibleButton("##project", size, ImGuiButtonFlags_EnableNav))
    {
        if (selected != index)
            error.clear();
        selected = index;
    }
    const bool hovered = ImGui::IsItemHovered();
    const bool active = selected == index;
    if (hovered && active && entry.available() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        edit(entry.root);
    if (active && scrollToSelection)
        ImGui::SetScrollHereY();
    ImGui::PopID();

    if (!ImGui::IsItemVisible())
        return;

    auto draw = ImGui::GetWindowDrawList();
    const float right = pos.x + size.x - 16;
    if (active || hovered)
    {
        const auto color = active ? IM_COL32(44, 75, 110, 255) : IM_COL32(48, 49, 52, 255);
        draw->AddRectFilled(pos, pos + size, color, 5);
    }

    auto tile = pos + ImVec2(10, 7);
    draw->AddRectFilled(tile, tile + ImVec2(60, 60), IM_COL32(47, 57, 75, 255), 8);
    logo(projectLogo, tile + ImVec2(6, 6), 48, !entry.available());

    const auto textColor = entry.available() ? normal : muted;
    const auto detailColor = active ? IM_COL32(196, 216, 240, 255) : muted;
    const float left = pos.x + 86;
    const float baseline = pos.y + 44;
    const auto directory = Projects::utf8(entry.root);
    const auto date = localTime(entry.modified);
    const float dateLeft = right - ImGui::CalcTextSize(date.c_str()).x;
    const float versionLeft = dateLeft - 24 - ImGui::CalcTextSize(entry.version.c_str()).x;

    draw->PushClipRect({left, pos.y}, {right, pos.y + 36}, true);
    draw->AddText(bold, 17, {left, pos.y + 12}, textColor, entry.name.c_str());
    draw->PopClipRect();

    draw->PushClipRect({left, baseline}, {versionLeft - 16, pos.y + size.y}, true);
    draw->AddText({left, baseline}, entry.available() ? detailColor : warning, "\uE188");
    draw->AddText({left + 26, baseline}, detailColor, directory.c_str());
    draw->PopClipRect();
    draw->AddText({versionLeft, baseline}, textColor, entry.version.c_str());
    draw->AddText({dateLeft, baseline}, detailColor, date.c_str());

    if (hovered)
    {
        if (!entry.error.empty())
            ImGui::SetTooltip("%s\n%s", directory.c_str(), entry.error.c_str());
        else if (ImGui::CalcTextSize(directory.c_str()).x > versionLeft - left - 42)
            ImGui::SetTooltip("%s", directory.c_str());
    }
}

void ProjectWindow::list()
{
    if (entries.empty())
    {
        const auto center = ImGui::GetCursorScreenPos() + ImGui::GetContentRegionAvail() * 0.5f;
        const auto message = "Create a new project or import project.lightsteam";
        auto draw = ImGui::GetWindowDrawList();
        logo(projectLogo, center - ImVec2(28, 54), 56, true);
        draw->AddText(center + ImVec2(-ImGui::CalcTextSize(message).x * 0.5f, 20), muted, message);
        return;
    }

    for (int i = 0; i < int(entries.size()); ++i)
        row(i);
    scrollToSelection = false;
}

void ProjectWindow::actions()
{
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::BeginDisabled(selected < 0 || !entries[selected].available());
    const bool open = actionButton("Edit", "\uE104", width);
    if (actionButton("Rename", "\uE13E", width))
        show(Action::Rename);
    if (actionButton("Duplicate", "\uE16F", width))
        show(Action::Duplicate);
    ImGui::EndDisabled();

    ImGui::BeginDisabled(selected < 0);
    if (actionButton("Delete", "\uE107", width))
        show(Action::Delete);
    ImGui::EndDisabled();

    const bool missing = std::ranges::any_of(entries, &Projects::Entry::missing);
    ImGui::BeginDisabled(!missing);
    if (actionButton("Remove Missing", "\uE108", width))
        show(Action::RemoveMissing);
    ImGui::EndDisabled();

    if (open)
        edit(entries[selected].root);
}

void ProjectWindow::draw()
{
    const bool hasFocus = SDL_GetKeyboardFocus() == window;
    if (hasFocus && !focused && pending == Action::None && !browser.valid())
    {
        try
        {
            refresh(selected >= 0 ? entries[selected].root : fs::path{});
        }
        catch (const std::exception& failure)
        {
            error = failure.what();
        }
    }
    focused = hasFocus;
    handleBrowser();

    const auto viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10, 8});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove;
    ImGui::Begin("Lightsteam", nullptr, flags);
    ImGui::PopStyleVar(3);

    const auto top = ImGui::GetCursorScreenPos();
    auto draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(viewport->Pos, viewport->Pos + ImVec2(viewport->Size.x, 48), IM_COL32(21, 21, 23, 255));
    if (wordmark)
    {
        const auto start = top - ImVec2(6, 4);
        draw->AddImage(Graphics::uiTexture(wordmark), start, start + ImVec2(162, 40));
    }
    else
        draw->AddText(bold, 21, top + ImVec2(0, 5), normal, "Lightsteam");

    ImGui::SetCursorPosY(56);
    ImGui::BeginDisabled(browser.valid());
    if (actionButton("Create", "\uE109", 94))
        show(Action::Create);
    ImGui::SameLine();
    if (actionButton("Import", "\uE188", 94))
        browse(true);

    const float height = ImGui::GetContentRegionAvail().y - 28;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6, 6});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {5, 3});
    if (ImGui::BeginChild("Projects", {-166, height}, ImGuiChildFlags_AlwaysUseWindowPadding))
        list();
    ImGui::EndChild();
    ImGui::SameLine();
    if (ImGui::BeginChild("Actions", {0, height}, ImGuiChildFlags_AlwaysUseWindowPadding))
        actions();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::EndDisabled();

    const auto version = "Lightsteam Engine " + Projects::engineVersion();
    const float versionLeft = viewport->Pos.x + viewport->Size.x - ImGui::CalcTextSize(version.c_str()).x - 12;
    const float footer = viewport->Pos.y + viewport->Size.y - 24;
    draw->AddText({versionLeft, footer}, muted, version.c_str());
    if (!error.empty() && pending == Action::None)
    {
        draw->PushClipRect({top.x, footer}, {versionLeft - 12, footer + 24}, true);
        draw->AddText({top.x, footer}, warning, error.c_str());
        draw->PopClipRect();
        if (ImGui::IsMouseHoveringRect({top.x, footer}, {versionLeft - 12, footer + 24}))
            ImGui::SetTooltip("%s", error.c_str());
    }

    dialog();
    ImGui::End();
}
