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
void TestSettingsUI(const std::filesystem::path& directory)
{
	const auto fixture = directory / "settings-ui";
	std::filesystem::create_directories(fixture);
	ModuleAI ai(nullptr, fixture);
	assert(ai.Init() && !ai.IsEnabled() && ai.Profiles().empty());
	Ember::Profile profile;
	profile.name = "Local";
	profile.provider = Ember::Provider::Ollama;
	profile.endpoint = Ember::DefaultEndpoint(profile.provider);
	assert(ai.Save(profile, {}, false).empty());
	assert(ai.Select(profile.id).empty());

	ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {900, 1024};
	io.ConfigInputTrickleEventQueue = false;
	io.Fonts->Build();
	EmberSettings page;
	float width = 670;
	bool permissions = false;
	auto frame = [&](const char* activate = nullptr)
	{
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
	auto type = [&](const char* field, const char* text)
	{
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
	assert(ai.IsEnabled());
	type("##model", "fixture-model");
	frame("Advanced");
	frame("Stream responses");
	assert(ai.Active()->model.empty() && ai.Active()->stream);
	frame("Save profile");
	assert(ai.Active()->model == "fixture-model" && !ai.Active()->stream);

	frame("Add profile");
	type("##name", "Discard this profile");
	frame("Discard");
	width = 210;
	frame("Stream responses");
	frame("Save profile");
	assert(ai.Profiles().size() == 1 && ai.Active()->id == profile.id && ai.Active()->stream);
	frame("Enable Ember");
	assert(!ai.IsEnabled() && ImGui::GetDrawData()->TotalVtxCount > 0);
	permissions = true;
	width = 670;
	frame();
	auto toggle = [&](const char* group, const char* name)
	{
		auto seed = ImGui::FindWindowByName("Settings")->GetID(group);
		if (strcmp(name, "##all")) seed = ImHashStr(group, 0, seed);
		ImGui::ActivateItemByID(ImHashStr(name, 0, seed));
		frame();
	};
	using namespace Ember::Access;
	assert(ai.GetPermissions() == defaults);
	toggle("Development", "Code Editor");
	assert(ai.GetPermissions() == (defaults & ~Code));
	toggle("Development", "##all");
	assert(ai.GetPermissions() == (defaults | Chat));
	toggle("Help", "About");
	assert(ai.GetPermissions() == (defaults | Chat | About));
	frame("Reset to defaults");
	assert(ai.GetPermissions() == defaults && !ai.IsEnabled() && ai.Active()->model == "fixture-model");
	GameFiles::Write(fixture / "pack/grilling/SKILL.md", "---\nname: grilling\ndescription: Design\n---\nInterview");
	ai.skills.Open(fixture / "skills-user", fixture / "pack");
	ai.skills.SetProject(fixture);
	Ember::ProjectInstructions document;
	document.skills = &ai.skills;
	Ember::SkillSettings library;
	auto instructions = [&](bool source = true)
	{
		ImGui::NewFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({860, 800});
		ImGui::Begin("Project");
		if (source) document.Draw();
		else library.Draw(ai.skills);
		ImGui::End();
		ImGui::Render();
	};
	instructions(false);
	instructions();
	ImGui::ActivateItemByID(ImGui::FindWindowByName("Project")->GetID("##agents"));
	instructions();
	io.AddInputCharactersUTF8("Use $gri");
	instructions();
	io.AddKeyEvent(ImGuiKey_Enter, true);
	instructions();
	assert(document.text == "Use $grilling " && ai.skills.agents.empty());
	io.AddKeyEvent(ImGuiKey_Enter, false);
	instructions();
	io.AddKeyEvent(ImGuiMod_Ctrl, true);
	io.AddKeyEvent(ImGuiKey_S, true);
	instructions();
	assert(ai.skills.projectTrusted && GameFiles::Read(fixture / "AGENTS.md") == document.text);
	io.AddKeyEvent(ImGuiKey_S, false);
	io.AddKeyEvent(ImGuiMod_Ctrl, false);
	instructions();
	io.AddInputCharactersUTF8("@gri");
	instructions();
	io.AddKeyEvent(ImGuiKey_Enter, true);
	instructions();
	assert(document.text.ends_with("@gri\n"));
	GameFiles::Write(fixture / "AGENTS.md", "External change");
	ai.skills.ReadProject();
	instructions();
	assert(document.text.ends_with("@gri\n") && !ai.skills.projectTrusted);
	ImGui::DestroyContext();
}
