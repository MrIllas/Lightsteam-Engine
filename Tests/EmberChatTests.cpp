#ifdef NDEBUG
#undef NDEBUG
#endif
#include "WindowAIChat.h"
#include "GameConfig.h"
#include <cassert>
#include <string_view>

void TestChats(const std::filesystem::path& directory)
{
	const auto path = directory / "chats";
	ModuleAI ai(nullptr, path);
	assert(ai.Init());
	Ember::Chats chats(ai);
	chats.Current().draft = "Offline draft";
	assert(chats.Unavailable() && !chats.Send());
	Ember::Profile p;
	p.name = "Local";
	p.provider = Ember::Provider::Ollama;
	p.endpoint = Ember::DefaultEndpoint(p.provider);
	p.model = "first";
	assert(ai.Save(p, {}, false).empty() && ai.Enable(true).empty());
	chats.Sync();
	assert(!chats.Unavailable() && chats.Current().draft == "Offline draft");
	const int first = chats.Current().id;
	chats.Current().draft = "Private draft";
	chats.Current().pinned = true;
	chats.Current().title = "Keep this title";
	chats.Quote("two\nlines", false);
	assert(chats.Current().draft == "Private draft\n> two\n> lines\n\n");
	chats.Quote("context", true);
	assert(chats.Current().id != first && chats.Current().draft == "> context\n\n");
	assert(!chats.Current().job && chats.Current().turns.empty());
	chats.Remove(chats.Current().id);
	assert(chats.Current().id == first && chats.Current().pinned);

	auto cloud = Ember::Profile{};
	cloud.name = "Cloud";
	cloud.model = "first";
	assert(ai.Save(cloud, {}, false).empty() && ai.Select(cloud.id).empty());
	// Changing the provider, model or server keeps the open conversation.
	auto kept = [&]
	{
		chats.Sync();
		return chats.All().size() == 1 && chats.Current().id == first && chats.Current().title == "Keep this title" &&
			chats.Current().draft.starts_with("Private draft");
	};
	assert(!chats.Send()); // The cloud profile has no key.
	assert(kept() && chats.Unavailable());
	assert(ai.Select(p.id).empty() && kept());
	p.model = "second";
	assert(ai.Save(p, {}, false).empty() && kept());
	p.endpoint = "http://localhost:20000";
	assert(ai.Save(p, {}, false).empty() && kept());
	// Work continues with another profile and stops when no profile remains active.
	int steps = 0;
	chats.editor.execute = [&](const Ember::Step&) -> Ember::Json
	{
		++steps;
		return "ok";
	};
	auto& work = chats.Current().turns.emplace_back();
	work.plan.steps = {{"hierarchy"}, {"hierarchy"}};
	assert(ai.Select(cloud.id).empty() && kept() && steps == 1 && chats.Current().Busy());
	assert(ai.Remove(cloud.id).empty() && !ai.Active() && kept());
	assert(steps == 1 && !chats.Current().Busy() && work.error.contains("no active profile"));
	assert(ai.Select(p.id).empty());
	assert(!GameFiles::Read(path / "ember.json").contains("Private draft"));
	assert(Ember::Chats(ai).Current().draft.empty());

	Ember::Chats parallel(ai);
	std::vector<std::string> executed;
	bool playing = false;
	parallel.editor.playing = [&] { return playing; };
	parallel.editor.execute = [&](const Ember::Step& step) -> Ember::Json
	{
		executed.push_back(step.action);
		if (step.action == "play") playing = true;
		if (step.action == "stop") playing = false;
		return "ok";
	};
	auto& one = parallel.Current();
	auto& firstPlan = one.turns.emplace_back().plan;
	firstPlan.steps = {{"play"}, {"hierarchy"}};
	parallel.Create();
	auto& two = parallel.Current();
	auto& secondPlan = two.turns.emplace_back().plan;
	secondPlan.steps = {{"inspect"}, {"transform"}};
	parallel.Select(one.id);
	parallel.Sync();
	parallel.Select(two.id);
	parallel.Sync();
	assert(playing && executed == std::vector<std::string>({"play", "hierarchy"}));
	assert(two.turns.back().queuedForEditor);
	firstPlan.steps.push_back({"stop"});
	parallel.Sync();
	parallel.Sync();
	parallel.Sync();
	assert(!playing && executed == std::vector<std::string>({"play", "hierarchy", "stop", "inspect", "transform"}));
	assert(!two.Busy() && !one.Busy());

	executed.clear();
	auto& approval = one.turns.emplace_back().plan;
	approval.steps = {{"delete_object"}};
	approval.steps.front().approval = "Remove?";
	parallel.Select(one.id);
	parallel.Sync();
	assert(one.Waiting());
	two.turns.emplace_back().plan.steps = {{"inspect"}};
	parallel.Sync();
	assert(!two.Busy() && executed == std::vector<std::string>{"inspect"});
	parallel.Approve(false);
	assert(!one.Busy());
	executed.clear();
	parallel.editor.prepare = [&](int id, Ember::Step&) { return id != one.id; };
	one.turns.emplace_back().plan.steps = {{"transform"}};
	two.turns.emplace_back().plan.steps = {{"code_list"}};
	parallel.Sync();
	assert(one.Busy() && !two.Busy() && executed == std::vector<std::string>{"code_list"});
	parallel.editor.prepare = {};
	parallel.Sync();
	assert(!one.Busy() && executed.back() == "transform");
	const auto selected = parallel.Current().id;
	auto created = parallel.Manage({"new_chat"});
	assert(created != selected && parallel.Current().id == selected);

	Ember::Request context;
	context.input = "Next instruction";
	context.history.push_back({"Old decision", std::string(32000, 'x')});
	context.history.push_back({"Recent direction", "Yes"});
	one.turns.front().messages.user = "Original design";
	one.turns.emplace_back().continuation = true;
	auto& task = one.task.emplace();
	task.state = Ember::Checklist::Paused;
	task.title = "Design a level";
	task.notes = "Keep the spawn near the bridge";
	task.items = {{"Block out", "done", "Scene inspected", 2}, {"Place bridge", "working"}};
	Ember::PrepareContext(context, one, p);
	assert(context.history.size() == 1 && context.history.back().user == "Recent direction");
	assert(context.input.contains("Old decision") && context.input.contains("Original design"));
	assert(context.input.contains("Keep the spawn near the bridge") && context.input.size() < 4096);
	assert(one.turns.front().messages.user == "Original design");
	task.sceneBound = true;
	task.generation = 1;
	task.scenePath = "Project/Scenes/Main.sc";
	parallel.editor.scene = [] { return std::pair<uint64_t, std::string>{1, "Project/Scenes/Renamed.sc"}; };
	parallel.Sync();
	assert(task.scenePath == "Project/Scenes/Renamed.sc");
	parallel.editor.scene = [] { return std::pair<uint64_t, std::string>{2, "Project/Scenes/Other.sc"}; };
	parallel.Resume();
	assert(!one.Busy() && task.redirect && task.reason.contains("Renamed.sc") && task.state == Ember::Checklist::Paused);
	const auto restoredTask = Ember::ReadChecklist(Ember::SaveChecklist(task));
	assert(restoredTask.sceneBound && restoredTask.scenePath == task.scenePath && restoredTask.generation == 0);

	ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {1024, 800};
	int opened = 0;
	WindowAIChat window(ai, [&] { ++opened; });
	window.Start();
	window.Vault().Open(path);
	io.Fonts->Build();
	window.enabled = true;
	auto frame = [&](float width)
	{
		ImGui::NewFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({width, 586});
		window.Update();
		ImGui::Render();
		assert(ImGui::GetDrawData()->TotalVtxCount > 0);
	};
	auto child = [](std::string_view prefix) -> ImGuiWindow*
	{
		for (auto* item : ImGui::GetCurrentContext()->Windows)
		{
			if (item->Active && std::string_view(item->Name).starts_with(prefix)) return item;
		}
		return nullptr;
	};
	frame(789);
	frame(789);
	auto* body = child("Ember/Chat_");
	auto* sidebar = child("Ember/Conversations_");
	assert(body && sidebar);
	ImGui::ActivateItemByID(body->GetID("Vault"));
	frame(789);
	frame(320);
	assert(child("Ember/Chat_") && std::ranges::any_of(ImGui::GetCurrentContext()->Windows, [](auto* w)
	{
		return w->Active && std::string_view(w->Name).contains("##vaultItems");
	}));
	ImGui::ActivateItemByID(body->GetID("< Chat"));
	frame(320);
	frame(789);
	assert(std::ranges::any_of(ImGui::GetCurrentContext()->Windows, [](auto* w)
	{
		return w->Active && std::string_view(w->Name).contains("##attachments");
	}));
	// Configuration is available from the window options menu.
	auto options = [&]
	{
		ImGui::NewFrame();
		ImGui::Begin("Ember options");
		window.DrawOptions();
		ImGui::End();
		ImGui::Render();
	};
	options();
	ImGui::ActivateItemByID(ImGui::FindWindowByName("Ember options")->GetID("Configure Ember"));
	options();
	assert(opened == 1);
	frame(789);
	ImGui::ActivateItemByID(sidebar->GetID("+  New chat"));
	frame(789);
	// The sidebar scopes each row's controls with PushID(chat.id).
	const ImGuiID newChatMenu = ImHashStr("##more", 0, sidebar->GetID(2));
	auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
	auto action = [&](const char* item)
	{
		frame(789);
		ImGui::ActivateItemByID(newChatMenu);
		frame(789);
		frame(789);
		assert(popups.Size == 1 && popups.back().Window);
		ImGui::ActivateItemByID(popups.back().Window->GetID(item));
		frame(789);
		frame(789);
	};
	action("Pin");
	assert(popups.empty());
	action("Unpin");
	assert(popups.empty());
	action("Rename");
	assert(popups.Size == 1 && popups.back().Window);
	io.AddInputCharactersUTF8(" renamed");
	frame(789);
	ImGui::ActivateItemByID(popups.back().Window->GetID("Rename"));
	frame(789);
	assert(popups.empty());
	action("Delete");
	assert(popups.Size == 1 && popups.back().Window);
	ImGui::ActivateItemByID(popups.back().Window->GetID("Delete conversation"));
	frame(789);
	assert(popups.empty());
	frame(320);
	assert(!child("Ember/Conversations_"));
	ImGui::ActivateItemByID(body->GetID("##sidebar"));
	frame(320);
	frame(320);
	assert(!ImGui::GetCurrentContext()->OpenPopupStack.empty());
	ImGui::ClosePopupToLevel(0, true);
	const auto project = directory / "task-ui";
	std::filesystem::create_directories(project);
	parallel.vault.Open(project);
	parallel.Select(one.id);
	assert(parallel.SaveVault());
	const auto previous = std::filesystem::current_path();
	std::filesystem::current_path(project);
	window.Connect({});
	std::filesystem::current_path(previous);
	ImGui::GetCurrentContext()->LabelIcon = [](void*, const char* label) -> ImTextureID
	{
		return std::string_view(label) == "Ember.Activity" ? 9876 : 0;
	};
	frame(789);
	frame(789);
	auto activeChild = [](const char* name) -> ImGuiWindow*
	{
		for (auto* item : ImGui::GetCurrentContext()->Windows)
		{
			if (item->Active && std::string_view(item->Name).contains(name)) return item;
		}
		return nullptr;
	};
	auto* panel = activeChild("##checklist");
	assert(panel && activeChild("##objectives"));
	assert(std::ranges::any_of(sidebar->DrawList->CmdBuffer, [](auto& cmd) { return cmd.TexRef._TexID == 9876; }));
	ImGui::ActivateItemByID(panel->GetID("##fold"));
	frame(320);
	frame(320);
	assert(activeChild("##checklist") && !activeChild("##objectives") && activeChild("##attachments"));
	ImGui::ActivateItemByID(panel->GetID("Cancel task"));
	frame(320);
	frame(320);
	assert(!activeChild("##checklist"));
	puts("Editor coordination, task context, responsive checklist and activity sprite passed");
	ImGui::DestroyContext();
}
