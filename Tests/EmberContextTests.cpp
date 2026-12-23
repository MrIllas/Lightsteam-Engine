#ifdef NDEBUG
#undef NDEBUG
#endif
#include "ModuleAI.h"
#include "EmberComposer.h"
#include "EmberProtocol.h"
#include <ImGui/imgui_internal.h>
#include <cassert>

using namespace Ember;

static Profile KnownProfile(uint64_t window)
{
	Profile profile;
	profile.name = "Context";
	profile.provider = Provider::Ollama;
	profile.endpoint = DefaultEndpoint(profile.provider);
	profile.model = "fixture";
	auto models = std::make_shared<Models>();
	(*models)["fixture"].contextWindow = window;
	(*models)["other"].contextWindow = window;
	profile.models = models;
	return profile;
}

static void TestThresholds()
{
	Models catalog;
	ReadModels(Provider::Anthropic, R"({"data":[{"id":"claude","max_input_tokens":200000,"max_tokens":64000}]})", catalog);
	assert(catalog.at("claude").contextWindow == 200000);

	Profile profile = KnownProfile(200000);
	assert(profile.ContextWindow() == 200000 && AutomaticThreshold(profile) == 160000);
	profile.maxTokens = 100000;
	assert(AutomaticThreshold(profile) == 100000);
	profile.maxTokens = 0;
	profile.compactAt["fixture"] = 32000;
	assert(CompactionThreshold(profile) == 32000);
	profile.model = "other";
	assert(CompactionThreshold(profile) == 160000);
	profile.model = "fixture";
	profile.windowOverrides["fixture"] = 20000;
	assert(profile.ContextWindow() == 20000 && CompactionThreshold(profile) == 16000);

	const Profile unknown = KnownProfile(0);
	assert(!unknown.ContextWindow() && AutomaticThreshold(unknown) == FallbackWindow * 4 / 5);
	assert(ShortTokenCount(999) == "999" && ShortTokenCount(36300) == "36.3K");
	assert(ShortTokenCount(400000) == "400K" && ShortTokenCount(999960) == "1M");
}

static void TestMeasurement()
{
	Request request;
	request.instructions = std::string(4000, 's') + std::string(2000, 'k');
	RecordContext(request, ContextKind::Skills, "$guidance (Manual)", 2000);
	request.input = std::string(400, 'u') + std::string(800, 'd');
	RecordContext(request, ContextKind::References, "Lightsteam manual", 800);
	request.history.push_back({std::string(200, 'q'), std::string(200, 'a')});
	request.tools.push_back({"plan", std::string(396, 't'), nlohmann::json::object()});
	request.attachments.push_back({"shot.png", "image/png", "bytes"});
	RecordAttachment(request, "shot.png", 0, 0);
	const std::string sent = Encode(KnownProfile(0), request);
	MeasureContext(request);
	assert(Encode(KnownProfile(0), request) == sent); // Measuring never changes what is sent.

	Result result;
	result.text = std::string(40, 'r');
	const ContextUsage local = CompleteContext(request.context, result);
	assert(!local.exact);
	assert(local.Total(ContextKind::System) == 1000 && local.Total(ContextKind::Skills) == 500);
	assert(local.Total(ContextKind::References) == 200 && local.Total(ContextKind::Attachments) == 1024);
	assert(local.Total(ContextKind::Messages) == 100 + 100 + 10 && local.Total(ContextKind::Tools) == 100);

	result.usage.input = 7001;
	result.usage.output = 99;
	const ContextUsage exact = CompleteContext(request.context, result);
	assert(exact.exact && exact.Total() == 7100);
	assert(exact.Total(ContextKind::System) > exact.Total(ContextKind::Skills));

	result.usage = {};
	result.usage.reportedTotal = 5000;
	assert(CompleteContext(request.context, result).Total() == 5000);

	// A long PDF must not inflate the text categories.
	request.attachments.push_back({"book.pdf", "application/pdf", "bytes"});
	RecordAttachment(request, "book.pdf", 0, 1);
	result.usage = {};
	result.usage.input = 90000;
	result.usage.output = 10;
	const ContextUsage book = CompleteContext(request.context, result);
	assert(book.Total() == 90010 && book.Total(ContextKind::System) == 1000);
	assert(book.Total(ContextKind::Attachments) > 80000);
	assert(CompleteContext({}, result).Total() == 90010);
}

static void TestResearch()
{
	Json types;
	auto addType = [&](const char* type, const char* member, const char* signature)
	{
		Json entry = {{"name", member}, {"signature", signature}, {"writable", true}};
		types[type] = {{"members", Json::array({entry})}, {"values", nullptr}, {"usage", nullptr}};
	};
	addType("Lightsteam.Material", "Find", "Lightsteam.Material Find(System.String)");
	types["Lightsteam.Material"]["usage"] = "Use MeshRenderer.Material";
	addType("Lightsteam.MeshRenderer", "Material", "Lightsteam.Material Material");
	addType("Lightsteam.Input", "GetKey", "Boolean GetKey(Lightsteam.Key)");
	addType("Lightsteam.Light", "Color", "Lightsteam.Color Color");
	auto input = SearchCodeApi(types, "input");
	assert(input.size() == 1 && input.front().at("type") == "Lightsteam.Input");
	assert(input.front().at("members").front() == "Boolean GetKey(Lightsteam.Key) [writable]");
	assert(SearchCodeApi(types, "Lightsteam.Input.GetKey") == input);
	assert(SearchCodeApi(types, "GetKey") == input);
	assert(SearchCodeApi(types, "Input.Get") == input);
	assert(SearchCodeApi(types, "MeshRenderer").size() == 1);
	assert(SearchCodeApi(types, "Light").size() == 1);
	assert(SearchCodeApi(types, "Missing").empty());
	assert(SearchCodeApi(types, "").size() == types.size());

	Conversation chat;
	chat.task.emplace();
	Step found{"code_api", {{"search", "Input"}}};
	found.state = Step::Done;
	found.result = input.dump();
	Step missing{"search_docs", {{"query", "LostTopic"}}};
	missing.state = Step::Done;
	missing.result = "No matching documentation. Try fewer keywords.";
	chat.turns.emplace_back().plan.steps = {found, missing, found};
	chat.turns.emplace_back().continuation = true;
	auto& steps = chat.turns.back().plan.steps;
	steps = {found};
	steps.back().state = Step::Pending;
	assert(RepeatsResearch(chat, 0));
	steps.back().args["search"] = "Input.GetKey";
	assert(!RepeatsResearch(chat, 0));
	steps.push_back(found);
	assert(!RepeatsResearch(chat, 0));
	steps.clear();
	Step edit{"edit_code"};
	edit.state = Step::Done;
	steps.push_back(edit);
	steps.push_back(found);
	assert(!RepeatsResearch(chat, 1));
	steps.pop_back();
	steps.back().result = std::string(50000, 'x');
	Request request;
	PrepareContext(request, chat, KnownProfile(200000));
	assert(request.input.contains("3 code_api input -> Lightsteam.Input"));
	assert(request.input.contains("2 docs losttopic -> no matches"));
	assert(!request.input.contains("1 code_api input"));
	steps.clear();
	steps.push_back(found);
	steps.push_back(missing);
	steps.push_back(found);
	chat.turns.back().continuation = false;
	assert(!RepeatsResearch(chat, 2));
	steps.push_back(found);
	assert(RepeatsResearch(chat, 3));
	steps.clear();
	missing.args["query"] = "password=private";
	steps.push_back(missing);
	chat.task.reset();
	request = {};
	PrepareContext(request, chat, KnownProfile(200000));
	assert(!request.input.contains("Lightsteam.Input") && !request.input.contains("losttopic"));
	assert(!request.input.contains("password=private"));
}

static void TestCompaction()
{
	Conversation chat;
	chat.turns.emplace_back();
	Request original;
	original.input = "Next";
	for (int i = 0; i < 20; ++i)
	{
		original.history.push_back({"Question", std::string(9000, 'x')});
	}

	Profile profile = KnownProfile(200000);
	Request request = original;
	PrepareContext(request, chat, profile);
	assert(request.history.size() == 20); // Fits the automatic threshold.
	profile.compactAt["fixture"] = 32000;
	request = original;
	PrepareContext(request, chat, profile);
	assert(!request.history.empty() && request.history.size() < 20);
	assert(request.input.contains("Earlier conversation summary"));
	const size_t kept = request.history.size();
	profile.compactAt["fixture"] = 16000;
	request = original;
	PrepareContext(request, chat, profile);
	assert(request.history.size() < kept);
	auto& turn = chat.turns.back();
	auto add = [&](const std::string& action, const std::string& result)
	{
		Ember::Step step{action, Json::object()};
		step.state = Ember::Step::Done;
		step.result = result;
		turn.plan.steps.push_back(step);
	};
	add("hierarchy", "outdated");
	for (int i = 0; i < 80; ++i)
	{
		add("transform", "moved");
	}
	add("procedure", "verified grid");
	add("hierarchy", "updated");
	request = {};
	PrepareContext(request, chat, profile);
	assert(!request.input.contains("outdated") && request.input.contains("updated"));
	assert(request.input.contains("earlier_successful_actions") && request.input.contains("verified grid"));
	assert(turn.plan.steps.size() == 83 && request.input.size() < 1200);
	turn.editorUs = 1234;
	turn.requests = 2;
	turn.proceduralActions = 300;
	assert(turn.Details().contains("1.23 ms") && turn.Details().contains("300") && turn.Details().contains("Model requests  2"));
}

static void TestPanel(const std::filesystem::path& directory)
{
	const auto fixture = directory / "context";
	std::filesystem::create_directories(fixture);
	ModuleAI ai(nullptr, fixture);
	assert(ai.Init() && ai.Enable(true).empty());
	Profile profile = KnownProfile(200000);
	profile.windowOverrides["fixture"] = 12;
	assert(!ai.Save(profile, {}, false).empty());
	profile.windowOverrides["fixture"] = 400000;
	assert(ai.Save(profile, {}, false).empty());

	ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = {800, 700};
	io.ConfigInputTrickleEventQueue = false;
	io.Fonts->Build();
	EmberComposer composer;
	bool configured = false;
	composer.context.configure = [&] { configured = true; };
	Chats chats(ai);
	Conversation& chat = chats.Current();
	float width = 208;
	auto frame = [&](const char* activate = nullptr, ImGuiWindow* popup = nullptr)
	{
		if (activate)
		{
			ImGuiWindow* owner = popup ? popup : ImGui::FindWindowByName("Composer");
			ImGui::ActivateItemByID(popup ? owner->GetID(activate) : ImHashStr(activate, 0, owner->GetID(chat.id)));
		}
		ImGui::NewFrame();
		ImGui::SetNextWindowPos({0, 0});
		ImGui::SetNextWindowSize({width, 690});
		ImGui::Begin("Composer", nullptr, ImGuiWindowFlags_NoDecoration);
		ImGui::SetCursorPosY(600);
		ImGui::PushID(chat.id);
		composer.Draw(ai, chat, 70, true, false, &chats);
		ImGui::PopID();
		ImGui::End();
		ImGui::Render();
	};
	auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;

	// A new chat opens the panel too.
	frame();
	frame("##usage");
	frame();
	frame();
	assert(popups.Size == 1 && popups.back().Window);
	ImGuiWindow* panel = popups.back().Window;
	assert(panel->Pos.y >= 0 && panel->Pos.y + panel->Size.y < 670);

	chat.context.emplace();
	chat.context->exact = true;
	for (int i = 0; i < int(ContextKind::Count); ++i)
	{
		chat.context->items.push_back({ContextKind(i), "A rather long item name that needs shortening", 12000});
	}
	for (const float size : {208.f, 700.f})
	{
		width = size;
		frame();
		frame();
		assert(popups.Size == 1 && panel->Pos.x >= 0 && panel->Pos.x + panel->Size.x <= 800);
		assert(panel->ScrollMax.x == 0);
	}
	for (const char* list : {"Skills", "Tools", "References and documentation", "Attachments and screenshots"})
	{
		const float before = panel->ContentSize.y;
		frame(list, panel);
		frame();
		frame();
		assert(panel->ContentSize.y > before);
	}

	// Costs add a section. A narrow composer and panel still fit.
	const float uncharged = panel->ContentSize.y;
	Turn& turn = chat.turns.emplace_back();
	turn.modelName = "A model with a rather long name that needs shortening";
	turn.cost = .0312;
	turn.unpriced = true;
	turn.usage.input = 1000;
	turn.usage.cached = 800;
	for (const float size : {208.f, 700.f})
	{
		width = size;
		frame();
		frame();
		assert(popups.Size == 1 && panel->ContentSize.y > uncharged && panel->ScrollMax.x == 0);
	}
	const float collapsed = panel->ContentSize.y;
	frame("Cost per turn", panel);
	frame();
	frame();
	assert(panel->ContentSize.y > collapsed);

	frame("##threshold", panel);
	frame();
	frame();
	assert(popups.Size == 2);
	frame("32K", popups.back().Window);
	frame();
	assert(composer.error.empty() && ai.Active()->compactAt.at("fixture") == 32000);
	ModuleAI restored(nullptr, fixture);
	assert(restored.Init() && restored.Active()->ContextWindow() == 400000);
	assert(CompactionThreshold(*restored.Active()) == 32000);
	frame("##threshold", panel);
	frame();
	frame();
	frame("Auto (320K)", popups.back().Window);
	frame();
	assert(ai.Active()->compactAt.empty() && popups.Size == 1);

	// An unknown window links to its setting.
	Profile unknown = *ai.Active();
	unknown.models.reset();
	unknown.windowOverrides.clear();
	assert(ai.Save(unknown, {}, false).empty());
	frame();
	frame("Set the context window", panel);
	frame();
	assert(configured && popups.empty());
	ImGui::DestroyContext();
}

void TestContext(const std::filesystem::path& directory)
{
	TestThresholds();
	TestMeasurement();
	TestResearch();
	TestCompaction();
	TestPanel(directory);
}
