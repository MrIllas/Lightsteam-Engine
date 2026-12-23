#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ModuleAI.h"
#include "EmberComposer.h"
#include "GameConfig.h"
#include <ImGui/imgui_internal.h>
#include <cassert>

void TestComposer(const std::filesystem::path& directory)
{
	using Action = EmberComposer::Action;
	const auto fixture = directory / "composer";
	std::filesystem::create_directories(fixture);
	ModuleAI ai(nullptr, fixture);
	assert(ai.Init() && ai.Enable(true).empty());
	Ember::Profile local;
	local.name = "Local";
	local.provider = Ember::Provider::Ollama;
	local.endpoint = Ember::DefaultEndpoint(local.provider);
	local.model = "fixture";
	assert(ai.Save(local, {}, false).empty());
	Ember::Profile cloud;
	cloud.name = "Deepseek";
	cloud.provider = Ember::Provider::DeepSeek;
	cloud.endpoint = Ember::DefaultEndpoint(cloud.provider);
	cloud.model = "deepseek-v4-pro";
	cloud.reasoning = "max";
	auto models = std::make_shared<Ember::Models>();
	(*models)["deepseek-flash"].name = "DeepSeek-V4.1-Flash";
	(*models)["deepseek-flash"].efforts = {"low", "high"};
	(*models)["deepseek-v4-pro"].name = "DeepSeek-V4-Pro";
	(*models)["deepseek-v4-pro"].efforts = {"high", "max"};
	cloud.models = models;
	assert(ai.Save(cloud, {}, false).empty());

	ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {800, 600};
	io.ConfigInputTrickleEventQueue = false;
	io.Fonts->Build();
	EmberComposer composer;
	Ember::Chats chats(ai);
	auto& chat = chats.Current();
	auto& draft = chat.draft;
	bool focus = false;
	float height = 0;
	auto frame = [&](const char* activate = nullptr, ImGuiWindow* popup = nullptr)
	{
		if (activate)
		{
			auto* owner = popup ? popup : ImGui::FindWindowByName("Composer");
			const auto scope = popup || std::string_view(activate) == "##picker"
				? owner->ID
				: owner->GetID(chats.Current().id);
			ImGui::ActivateItemByID(ImHashStr(activate, 0, scope));
		}
		ImGui::NewFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({208, 570});
		ImGui::Begin("Composer", nullptr, ImGuiWindowFlags_NoDecoration);
		auto& current = chats.Current();
		height = composer.Height(current.draft, ImGui::GetContentRegionAvail().x, 140);
		ImGui::SetCursorPosY(550 - height);
		ImGui::PushID(current.id); // Same scope as WindowAIChat, including across model changes.
		auto action = composer.Draw(ai, current, height, true, focus, &chats);
		ImGui::PopID();
		focus = false;
		ImGui::End();
		ImGui::Render();
		return action;
	};

	frame();
	const float singleLine = height;
	assert(frame("##send") == Action::None);
	frame("##draft");
	io.AddInputCharactersUTF8("first");
	frame();
	io.AddKeyEvent(ImGuiMod_Shift, true);
	io.AddKeyEvent(ImGuiKey_Enter, true);
	assert(frame() == Action::None && draft == "first\n");
	io.AddKeyEvent(ImGuiKey_Enter, false);
	io.AddKeyEvent(ImGuiMod_Shift, false);
	io.AddInputCharactersUTF8("second");
	frame();
	assert(height > singleLine && draft == "first\nsecond");
	io.AddKeyEvent(ImGuiKey_Enter, true);
	assert(frame() == Action::Send);
	io.AddKeyEvent(ImGuiKey_Enter, false);
	draft.clear();
	chat.job = std::make_shared<Ember::Operation>();
	focus = true;
	frame();
	frame();
	assert(draft.empty() && height == singleLine);
	io.AddInputCharactersUTF8("next draft");
	assert(frame() == Action::None && draft == "next draft");
	assert(frame("##stop") == Action::Stop && draft == "next draft");
	chat.task.emplace();
	assert(frame("##send") == Action::Send);
	assert(frame("##stop") == Action::Stop);
	chat.task.reset();
	chat.job.reset();
	frame();
	assert(frame("##send") == Action::Send);
	draft.clear();
	frame();

	GameFiles::Write(fixture / "default/grilling/SKILL.md", "---\nname: grilling\ndescription: Ask questions\n---\nInterview");
	ai.skills.Open(fixture / "new-user", fixture / "default");
	assert(ai.skills.entries.at("grilling").Available());
	frame("##draft");
	io.AddInputCharactersUTF8("$gr");
	frame();
	assert(draft == "$gr");
	io.AddKeyEvent(ImGuiKey_Enter, true);
	auto completion = frame();
	assert(completion == Action::None && draft == "$grilling ");
	io.AddKeyEvent(ImGuiKey_Enter, false);
	frame();
	io.AddInputCharactersUTF8("@gri");
	frame();
	io.AddKeyEvent(ImGuiKey_Tab, true);
	assert(frame() == Action::None && draft == "$grilling @grilling ");
	io.AddKeyEvent(ImGuiKey_Tab, false);
	frame();
	io.AddInputCharactersUTF8("$g");
	frame();
	io.AddKeyEvent(ImGuiKey_Escape, true);
	assert(frame() == Action::None && draft.ends_with("$g"));
	io.AddKeyEvent(ImGuiKey_Escape, false);
	frame();
	chats.vault.identify = [](const auto&) { return "stable-file"; };
	chats.editor.execute = [](const Ember::Step& step)
	{
		if (step.action == "hierarchy") return Ember::Json::array({{{"id", "node-id"}, {"name", "Anchor"}}});
		return Ember::Json::array({{{"path", "Assets/Anchor.cs"}}});
	};
	io.AddInputCharactersUTF8(" @Anch");
	frame();
	assert(draft.ends_with(" @Anch"));
	io.AddKeyEvent(ImGuiKey_DownArrow, true);
	frame();
	io.AddKeyEvent(ImGuiKey_DownArrow, false);
	frame();
	io.AddKeyEvent(ImGuiKey_Enter, true);
	auto result = frame();
	assert(result == Action::None && draft.ends_with("@[Scene Objects: Anchor] "));
	assert(chat.mentions.at("@[Scene Objects: Anchor]").second == "node-id");
	io.AddKeyEvent(ImGuiKey_Enter, false);
	frame();
	io.AddKeyEvent(ImGuiKey_Enter, true);
	assert(frame() == Action::Send);
	io.AddKeyEvent(ImGuiKey_Enter, false);
	draft.clear();
	frame();

	// Cached models stay usable offline. Each click commits without an Apply step.
	assert(ai.Enable(false).empty());
	draft = "Local draft";
	assert(frame("##picker") == Action::None);
	frame();
	frame();
	auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
	assert(popups.Size == 1 && popups.back().Window);
	auto* menu = popups.back().Window;
	assert(menu->Pos.y > 0 && menu->Pos.y + menu->Size.y < 530);
	assert(menu->DC.ChildWindows.Size == 1);
	const auto model = "##model/" + cloud.id + "/deepseek-flash";
	assert(frame(model.c_str(), menu->DC.ChildWindows.front()) == Action::None);
	assert(ai.Active()->id == cloud.id && ai.Active()->model == "deepseek-flash");
	assert(ai.Active()->reasoning.empty()); // Flash does not support the previous Max setting.
	ModuleAI afterModel(nullptr, fixture);
	assert(afterModel.Init() && afterModel.Active()->model == "deepseek-flash");
	chats.Sync();
	assert(&chats.Current() == &chat && draft == "Local draft"); // The open chat and its draft stay.
	frame();
	assert(popups.Size == 1 && popups.back().Window == menu);
	assert(frame("##effort/max", menu) == Action::None);
	assert(ai.Active()->reasoning.empty() && popups.Size == 1);
	assert(frame("##effort/high", menu) == Action::None);
	assert(ai.Active()->reasoning == "high");
	frame();
	assert(composer.error.empty() && popups.empty());
	assert(ai.Active()->id == cloud.id && ai.Active()->model == "deepseek-flash");
	ModuleAI restored(nullptr, fixture);
	assert(restored.Init() && restored.Active() && restored.Active()->id == cloud.id);
	assert(restored.Active()->reasoning == "high");
	assert(restored.Active()->ModelName() == "DeepSeek-V4.1-Flash");
	// A late discovery result must also drop an effort that the model no longer accepts.
	auto latest = std::make_shared<Ember::Models>(*models);
	latest->at("deepseek-flash").efforts = {"low"};
	ai.RememberModels(cloud, latest);
	assert(ai.Active()->model == "deepseek-flash" && ai.Active()->reasoning.empty());
	ImGui::DestroyContext();
}
