#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ModuleAI.h"
#include "EmberSettings.h"
#include "EmberSkillUI.h"
#include "GameConfig.h"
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
    bool permissions = false;
    auto frame = [&](const char* activate = nullptr) {
        if (activate) ImGui::ActivateItemByID(ImGui::FindWindowByName("Settings")->GetID(activate));
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({width, 1000});
        ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoDecoration);
        ImGui::PushItemWidth(-1);
        if (permissions) page.DrawPermissions(ai);
        else page.Draw(ai);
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
    permissions = true;
    width = 670;
    frame();
    auto toggle = [&](const char* group, const char* name) {
        auto seed = ImGui::FindWindowByName("Settings")->GetID(group);
        if (strcmp(name,"##all")) seed = ImHashStr(group,0,seed);
        ImGui::ActivateItemByID(ImHashStr(name,0,seed));
        frame();
    };
    using namespace Ember::Access;
    assert(ai.permissions() == defaults);
    toggle("Development","Code Editor");
    assert(ai.permissions() == (defaults & ~Code));
    toggle("Development","##all");
    assert(ai.permissions() == (defaults | Chat));
    toggle("Help","About");
    assert(ai.permissions() == (defaults | Chat | About));
    frame("Reset to defaults");
    assert(ai.permissions() == defaults && !ai.enabled() && ai.active()->model == "fixture-model");
    GameFiles::write(fixture/"pack/grilling/SKILL.md","---\nname: grilling\ndescription: Design\n---\nInterview");
    ai.skills.open(fixture/"skills-user",fixture/"pack");
    ai.skills.setProject(fixture);
    Ember::ProjectInstructions document;
    document.skills=&ai.skills;
    Ember::SkillSettings library;
    auto instructions=[&](bool source=true) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize({860,800});
        ImGui::Begin("Project");
        if (source) document.draw();
        else library.draw(ai.skills);
        ImGui::End();
        ImGui::Render();
    };
    instructions(false);
    instructions();
    ImGui::ActivateItemByID(ImGui::FindWindowByName("Project")->GetID("##agents"));
    instructions();
    io.AddInputCharactersUTF8("Use $gri");
    instructions();
    io.AddKeyEvent(ImGuiKey_Enter,true);
    instructions();
    assert(document.text=="Use $grilling " && ai.skills.agents.empty());
    io.AddKeyEvent(ImGuiKey_Enter,false);
    instructions();
    io.AddKeyEvent(ImGuiMod_Ctrl,true);
    io.AddKeyEvent(ImGuiKey_S,true);
    instructions();
    assert(ai.skills.projectTrusted && GameFiles::read(fixture/"AGENTS.md")==document.text);
    io.AddKeyEvent(ImGuiKey_S,false);
    io.AddKeyEvent(ImGuiMod_Ctrl,false);
    instructions();
    io.AddInputCharactersUTF8("@gri");
    instructions();
    io.AddKeyEvent(ImGuiKey_Enter,true);
    instructions();
    assert(document.text.ends_with("@gri\n"));
    GameFiles::write(fixture/"AGENTS.md","External change");
    ai.skills.readProject();
    instructions();
    assert(document.text.ends_with("@gri\n") && !ai.skills.projectTrusted);
    ImGui::DestroyContext();
}
