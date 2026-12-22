#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ModuleAI.h"
#include "EmberSettings.h"
#include <ImGui/imgui_internal.h>
#include <cassert>

// Drive real widgets through a private ImGui context. No OS input, GPU or provider.
void testSettingsUI(const std::filesystem::path& directory)
{
    const auto fixture = directory / "settings-ui";
    std::filesystem::create_directories(fixture);
    ModuleAI ai(nullptr, fixture);
    assert(ai.Init() && !ai.enabled() && ai.profiles().empty());
    Ember::Profile profile;
    profile.name = "Local";
    profile.provider = Ember::Provider::Ollama;
    profile.endpoint = Ember::defaultEndpoint(profile.provider);
    assert(ai.save(profile, {}, false).empty());
    assert(ai.select(profile.id).empty());

    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {900, 1024};
    io.ConfigInputTrickleEventQueue = false;
    io.Fonts->Build();
    EmberSettings page;
    float width = 670;
    auto frame = [&](const char* activate = nullptr) {
        if (activate) ImGui::ActivateItemByID(ImGui::FindWindowByName("Settings")->GetID(activate));
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({width, 1000});
        ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoDecoration);
        ImGui::PushItemWidth(-1);
        page.Draw(ai);
        ImGui::PopItemWidth();
        ImGui::End();
        ImGui::Render();
    };
    auto type = [&](const char* field, const char* text) {
        frame(field);
        io.AddInputCharactersUTF8(text);
        frame();
        io.AddKeyEvent(ImGuiKey_Enter, true);
        frame();
        io.AddKeyEvent(ImGuiKey_Enter, false);
        frame();
    };

    frame();
    frame("Enable Ember");
    assert(ai.enabled());
    type("##model", "fixture-model");
    frame("Advanced");
    frame("Stream responses");
    assert(ai.active()->model.empty() && ai.active()->stream);
    frame("Save profile");
    assert(ai.active()->model == "fixture-model" && !ai.active()->stream);

    frame("Add profile");
    type("##name", "Discard this profile");
    frame("Discard");
    width = 210;
    frame("Stream responses");
    frame("Save profile");
    assert(ai.profiles().size() == 1 && ai.active()->id == profile.id && ai.active()->stream);
    frame("Enable Ember");
    assert(!ai.enabled() && ImGui::GetDrawData()->TotalVtxCount > 0);
    ImGui::DestroyContext();
}
