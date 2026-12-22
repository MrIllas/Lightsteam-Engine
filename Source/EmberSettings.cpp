#include "EmberSettings.h"
#include "ModuleAI.h"
#include "EmberProtocol.h"
#include "EditorTheme.h"
#include <ImGui/imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <algorithm>

using namespace Ember;

namespace
{
    void Label(const char* label)
    {
        const float width = ImGui::GetContentRegionAvail().x;
        const float font = ImGui::GetFontSize();
        const float offset = ImMin(12 * font, width * 0.44f);
        if (width > 23 * font && ImGui::CalcTextSize(label).x < offset) {
            const float start = ImGui::GetCursorPosX();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label);
            ImGui::SameLine(start + offset);
        } else ImGui::TextWrapped("%s", label);
    }

    void Status(const std::string& message, ImVec4 color)
    {
        if (message.empty()) return;
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::PopStyleColor();
    }

    void Beside(const char* button)
    {
        const auto& style = ImGui::GetStyle();
        const float end = ImGui::GetItemRectMax().x + style.ItemSpacing.x
            + ImGui::CalcTextSize(button).x + style.FramePadding.x * 2;
        if (end <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
            ImGui::SameLine();
    }
}

EmberSettings::~EmberSettings()
{
    ClearInput();
    if (test) test->cancel();
}

void EmberSettings::ClearInput()
{
    SecureZeroMemory(key, sizeof(key));
    // ImGui can reapply its last edit when the old field loses focus.
    ++keyRevision;
}

void EmberSettings::ResetConnection()
{
    if (test) test->cancel();
    test.reset();
    draft.models.reset();
    connection.clear();
    filter.clear();
}

void EmberSettings::Load(const Profile* profile)
{
    ResetConnection();
    ClearInput();
    draft = profile ? *profile : Profile{};
    savedProfile = draft;
    dirty = clearKey = false;
    loaded = true;
    error.clear();
}

void EmberSettings::DrawProfiles(ModuleAI& ai)
{
    ImGui::SeparatorText("General");
    bool enabled = ai.enabled();
    if (ImGui::Checkbox("Enable Ember", &enabled)) {
        error = ai.enable(enabled);
        if (!ai.enabled()) ResetConnection();
    }
    const Profile* active = ai.active();
    Label("Active profile");
    ImGui::BeginDisabled(ai.profiles().empty());
    if (ImGui::BeginCombo("##active", active ? active->name.c_str() : "Select a saved profile")) {
        for (const auto& profile : ai.profiles()) {
            if (ImGui::Selectable(profile.name.c_str(), active == &profile)) {
                error = ai.select(profile.id);
                if (error.empty() && !dirty) Load(ai.active());
                break;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();

    ImGui::SeparatorText("Providers");
    if (!ai.profiles().empty()) {
        ImGui::BeginDisabled(dirty);
        Label("Edit profile");
        if (ImGui::BeginCombo("##edit", draft.id.empty() ? "New profile" : draft.name.c_str())) {
            for (const auto& profile : ai.profiles())
                if (ImGui::Selectable(profile.name.c_str(), draft.id == profile.id)) Load(&profile);
            ImGui::EndCombo();
        }
        if (ImGui::Button("Add profile")) {
            Load(nullptr);
            dirty = true;
        }
        Beside("Remove");
        ImGui::BeginDisabled(draft.id.empty());
        if (ImGui::Button("Remove")) ImGui::OpenPopup("Remove profile?");
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (ImGui::BeginPopupModal("Remove profile?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("Remove %s and its saved API key?", draft.name.c_str());
            if (ImGui::Button("Remove")) {
                error = ai.remove(draft.id);
                if (error.empty()) Load(ai.active());
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    Label("Profile name");
    dirty |= ImGui::InputTextWithHint("##name", "Name this profile", &draft.name);
    Label("Provider");
    if (ImGui::BeginCombo("##provider", providerName(draft.provider))) {
        for (auto item : {Provider::OpenAI, Provider::Anthropic, Provider::DeepSeek,
                          Provider::Ollama, Provider::LMStudio, Provider::LlamaCpp}) {
            if (ImGui::Selectable(providerName(item), item == draft.provider) && draft.provider != item) {
                draft.provider = item;
                draft.endpoint = defaultEndpoint(item);
                draft.model.clear();
                draft.reasoning.clear();
                draft.temperature = -1;
                ClearInput();
                clearKey = draft.hasKey;
                ResetConnection();
                dirty = true;
            }
        }
        ImGui::EndCombo();
    }
}

void EmberSettings::DrawConnection(ModuleAI& ai)
{
    if (local(draft.provider)) {
        Label("Server URL");
        if (ImGui::InputTextWithHint("##url", defaultEndpoint(draft.provider).c_str(), &draft.endpoint)) {
            // A key entered for the previous server must never follow an address edit.
            ClearInput();
            clearKey = draft.hasKey;
            ResetConnection();
            dirty = true;
        }
        if (draft.endpoint.starts_with("http://"))
            Status("HTTP is unencrypted. Use HTTPS for private data over a network.", EditorTheme::Warning);
    }

    Label("API key");
    const bool saved = draft.hasKey && !clearKey;
    const char* hint = saved ? "Saved. Type to replace" : local(draft.provider) ? "Optional" : "Enter API key";
    ImGui::PushID(keyRevision);
    if (ImGui::InputTextWithHint("##key", hint, key, sizeof(key),
        ImGuiInputTextFlags_Password | ImGuiInputTextFlags_NoUndoRedo | ImGuiInputTextFlags_CharsNoBlank)) {
        ResetConnection();
        dirty = true;
    }
    ImGui::SetItemTooltip("Saved keys are kept in Windows Credential Manager.");
    ImGui::PopID();
    if (saved && ImGui::SmallButton("Clear saved key")) {
        ClearInput();
        clearKey = dirty = true;
        ResetConnection();
    }
    if (clearKey && !key[0]) Status("Saving will remove the previous key.", EditorTheme::Warning);

    if (test && test->done()) {
        const auto& result = test->result();
        failed = !result.error.empty();
        if (!failed) {
            draft.models = std::make_shared<Models>(result.models);
            if (!key[0] && !clearKey) ai.rememberModels(draft, draft.models);
        }
        connection = failed ? result.error : "Connected in " + std::to_string(result.elapsedMs)
            + " ms. Found " + std::to_string(result.models.size()) + (result.models.size() == 1 ? " model." : " models.");
        test.reset();
    }
    if (test) {
        if (ImGui::Button("Cancel test")) ResetConnection();
        Beside("Checking connection...");
        ImGui::TextDisabled("Checking connection...");
    } else {
        ImGui::BeginDisabled(!ai.enabled());
        if (ImGui::Button("Test connection")) {
            ResetConnection();
            test = ai.test(draft, key, clearKey && !key[0]);
        }
        ImGui::EndDisabled();
        const char* note = ai.enabled() ? "Refreshes models only" : "Enable Ember to test";
        Beside(note);
        ImGui::TextDisabled("%s", note);
    }
    Status(connection, failed ? EditorTheme::Error : EditorTheme::Success);
}

void EmberSettings::DrawModel()
{
    Label("Model ID");
    const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
    const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
    const bool listed = draft.models && !draft.models->empty();
    if (listed) ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() - gap);
    dirty |= ImGui::InputTextWithHint("##model", "Enter a model ID", &draft.model);
    if (!listed) return;
    if (!draft.model.empty()) ImGui::SetItemTooltip("%s", draft.modelInfo().description(draft.model).c_str());

    ImGui::SameLine(0, gap);
    ImGui::SetNextWindowSizeConstraints({width, 0}, {width, ImGui::GetFrameHeightWithSpacing() * 9});
    if (ImGui::BeginCombo("##models", nullptr, ImGuiComboFlags_NoPreview | ImGuiComboFlags_PopupAlignLeft)) {
        if (ImGui::IsWindowAppearing()) {
            filter.clear();
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##filter", "Search models", &filter, ImGuiInputTextFlags_EscapeClearsAll);
        bool any = false;
        for (const auto& [model, info] : *draft.models) {
            const auto& name = info.name.empty() ? model : info.name;
            if (!filter.empty() && !ImStristr(model.c_str(), nullptr, filter.c_str(), nullptr) &&
                !ImStristr(name.c_str(), nullptr, filter.c_str(), nullptr)) continue;
            any = true;
            ImGui::PushID(model.c_str());
            if (ImGui::Selectable(name.c_str(), model == draft.model)) {
                draft.model = model;
                dirty = true;
            }
            ImGui::SetItemTooltip("%s", info.description(model).c_str());
            ImGui::PopID();
        }
        if (!any) ImGui::TextDisabled("No matching models");
        ImGui::EndCombo();
    }
    if (draft.modelName() != draft.model) {
        ImGui::TextDisabled("%s", draft.modelName().c_str());
        ImGui::SetItemTooltip("%s", draft.modelInfo().description(draft.model).c_str());
    }
}

void EmberSettings::DrawAdvanced()
{
    const auto options = reasoningOptions(draft);
    if (std::find(options.begin(), options.end(), draft.reasoning) == options.end()) draft.reasoning.clear();
    if (!supportsTemperature(draft)) draft.temperature = -1;
    if (!ImGui::CollapsingHeader("Advanced")) return;
    Label("Maximum output tokens");
    dirty |= ImGui::InputInt("##tokens", &draft.maxTokens, 0);
    ImGui::SetItemTooltip("%s", draft.provider == Provider::Anthropic ?
        "Use 0 for 4096 tokens. Anthropic requires an output limit." : "Use 0 for the default output limit.");
    if (!options.empty()) {
        Label("Reasoning effort");
        if (ImGui::BeginCombo("##reasoning", draft.reasoning.empty() ? "Provider default" : draft.reasoning.c_str())) {
            if (ImGui::Selectable("Provider default", draft.reasoning.empty())) {
                draft.reasoning.clear();
                dirty = true;
            }
            for (const auto& option : options) {
                if (ImGui::Selectable(option.c_str(), draft.reasoning == option)) {
                    draft.reasoning = option;
                    dirty = true;
                }
            }
            ImGui::EndCombo();
        }
    }
    if (supportsTemperature(draft)) {
        bool custom = draft.temperature >= 0;
        if (ImGui::Checkbox("Override temperature", &custom)) {
            draft.temperature = custom ? 1.f : -1.f;
            dirty = true;
        }
        if (custom) {
            Label("Temperature");
            const float limit = draft.provider == Provider::Anthropic ? 1.f : 2.f;
            dirty |= ImGui::SliderFloat("##temperature", &draft.temperature, 0.f, limit, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        }
    } else draft.temperature = -1;
    dirty |= ImGui::Checkbox("Stream responses", &draft.stream);
    Label("Timeout (seconds)");
    dirty |= ImGui::InputInt("##timeout", &draft.timeout, 0);
    ImGui::SetItemTooltip("Enter 1 to 3600 seconds.");
}

void EmberSettings::Draw(ModuleAI& ai)
{
    // Chat can change the active profile and model while Configuration is closed.
    // Keep an unsaved edit (including a replacement key) bound to its original profile.
    const auto* active = ai.active();
    const std::string activeId = active ? active->id : "";
    if (!loaded || (!dirty && lastActive != activeId)) Load(active);
    if (!draft.id.empty()) {
        const auto it = std::ranges::find(ai.profiles(), draft.id, &Profile::id);
        if (it != ai.profiles().end()) {
            if (draft.model == savedProfile.model) draft.model = it->model;
            if (draft.reasoning == savedProfile.reasoning) draft.reasoning = it->reasoning;
            if (draft.temperature == savedProfile.temperature) draft.temperature = it->temperature;
            if (!key[0] && !clearKey && draft.provider == it->provider && draft.endpoint == it->endpoint
                && !test) draft.models = it->models;
            savedProfile = *it;
        }
    }
    Status(ai.warning(), EditorTheme::Warning);
    DrawProfiles(ai);
    DrawConnection(ai);
    DrawModel();
    DrawAdvanced();

    ImGui::Spacing();
    ImGui::BeginDisabled(!dirty);
    if (ImGui::Button("Save profile")) {
        error = ai.save(draft, key, clearKey && !key[0]);
        if (error.empty()) {
            savedProfile = draft;
            ClearInput();
            dirty = clearKey = false;
        }
    }
    Beside("Discard");
    if (ImGui::Button("Discard")) {
        const auto& profiles = ai.profiles();
        auto it = std::find_if(profiles.begin(), profiles.end(), [this](const Profile& p) { return p.id == draft.id; });
        Load(it != profiles.end() ? &*it : ai.active());
    }
    ImGui::EndDisabled();
    Status(error, EditorTheme::Error);
    if (error.empty() && dirty) ImGui::TextDisabled("Unsaved profile changes");
    lastActive = ai.active() ? ai.active()->id : "";
    if (!draft.model.empty() && ImGui::CollapsingHeader("Token usage")) {
        const auto totals = ai.usage(draft.provider, draft.model);
        ImGui::TextWrapped("%s / %s", providerName(draft.provider), draft.modelName().c_str());
        ImGui::TextWrapped("Input %llu    Output %llu    Cached %llu    Reasoning %llu",
            totals.input, totals.output, totals.cached, totals.reasoning);
    }
}
