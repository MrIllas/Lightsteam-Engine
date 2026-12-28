#include "Application.h"
#include "ModuleEditor.h"
#include "EmberChat.h"
#include "EmberMedia.h"
#include "EmberProtocol.h"
#include "EmberWeb.h"
#include "EmberTrialRunner.h"
#include <algorithm>
#include "EmberScriptedModel.h"
#include "GameConfig.h"
#include "imgui.h"
#include <atomic>
#include <thread>

namespace
{
	using namespace Ember;

	void Require(bool value, const char* message)
	{
		if (!value) throw std::runtime_error(message);
	}

	void CheckWebResearch()
	{
		Require(PublicWebQuery("How do fixed physics steps work?") && PublicWebQuery("https://example.org/physics"),
			"Generic questions or direct public links were blocked");
		for (auto query : {"Lightsteam C# reference", "Light-Steam editor", "localhost", "https://127.0.0.1",
			"https://host.local/a", "file:///data", "https://example.org/?token=A", "https://a@b.org", "Assets/Player.cs",
			"name@example.org", "C:\\Private", "Bearer value", "line\ncode", "foo {}"})
		{
			Require(!PublicWebQuery(query), "Private or local research escaped validation");
		}
		Require(!PublicWebUrl(std::string("https://example.org/\0x", 22)), "Control character in source URL");
		Profile profile;
		profile.model = "unlisted";
		auto request = WebRequest("Fixed step interpolation");
		request.history.push_back({"private", "private"});
		request.instructions = "private";
		request.tools.push_back({"private", "private", Json::object()});
		request.attachments.emplace_back();
		for (auto provider : {Provider::OpenAI, Provider::ChatGPT, Provider::Anthropic, Provider::DeepSeek})
		{
			profile.provider = provider;
			const auto payload = Encode(profile, request);
			const auto body = Json::parse(payload);
			Require(!payload.contains("private") && payload.contains(request.input) && body.contains("tools"),
				"Web payload included editor context or lost the public question");
			if (UsesResponses(provider))
			{
				Require(body.at("tools").at(0).at("type") == "web_search" && body.at("store") == false &&
					body.at("stream") == (provider == Provider::ChatGPT), "Incorrect Responses web request");
			}
			else if (provider == Provider::Anthropic)
			{
				const auto page = Json::parse(EncodeWeb(profile, "https://example.org/page"));
				Require(body.at("tools").size() == 1 && page.at("tools").at(1).at("name") == "web_fetch",
					"Anthropic did not restrict web fetch to public links");
			}
			else Require(body.at("tools").at(1).at("type") == "deepseek_read_url" && !body.contains("tool_choice"),
				"Incorrect DeepSeek web tools");
		}
		profile.provider = Provider::ChatGPT;
		profile.stream = true;
		Result result;
		result.web = true;
		Decoder decoder(profile, result, [](const std::string&) {});
		decoder.Feed(R"(data: {"type":"response.completed","response":{"output":[{"type":"web_search_call","action":{"sources":[{"url":"https://example.org/page"},{"url":"file:///bad"}]}},{"type":"message","content":[{"type":"output_text","text":"Verified.","annotations":[{"type":"url_citation","title":"Example","url":"https://example.org/page"}]}]}]}})");
		decoder.Feed("\n\n");
		decoder.Finish();
		Require(result.text == "Verified." && result.webSources.size() == 1 && result.webSources.front().title == "Example",
			"Streamed citations were lost, duplicated or unsafe");
		ReadWebSources(Json::parse(R"({"content":[{"type":"text","citations":[{"url":"https://example.org/a"}]}]})"), result);
		ReadWebSources(Json::parse(R"({"tool_use_result":{"results":[{"content":[{"url":"https://example.org/b"}]}]}})"), result);
		ReadWebSources(Json::parse(R"({"choices":[{"message":{"content":"https://fake.org"}}]})"), result);
		Require(result.webSources.size() == 3, "Missing Claude citations or accepted a generated link as evidence");
		profile.provider = Provider::LMStudio;
		Require(!SupportsWeb(profile) && !PlanTool({"research"}, false, false).description.contains("search_web"),
			"Internet was enabled without a native capability");
		auto models = std::make_shared<Models>();
		ReadModels(Provider::OpenAI, R"({"data":[{"id":"unlisted","supports_web_search":false},{"id":"restricted","tools":[{"type":"web_search","supported":false}]}]})", *models);
		profile.models = models;
		profile.provider = Provider::OpenAI;
		Require(!SupportsWeb(profile), "A provider default overrode a disabled model capability");
		profile.model = "restricted";
		Require(!SupportsWeb(profile), "An explicitly disabled native tool stayed available");
		Require(DeniedInPractice(Approvals{}, "search_web"), "Practice allowed web access");
		puts("PASS native web tools, isolation, local documentation boundary, streaming and verified links");
	}

	void CheckTeamProgress()
	{
		Team team;
		for (auto* name : {"Spark", "Cinder", "Flare"})
		{
			team.workers.emplace_back(std::make_unique<Worker>())->name = name;
		}
		auto& first = *team.workers[0];
		team.workers[1]->depends = {"Spark"};
		team.workers[2]->depends = {"Cinder"};
		Require(team.Pending(), "A new assignment was ignored");
		first.status = "Paused";
		Require(!team.Pending(), "Ember would wait for work that only Ember can resume");
		first.userStopped = true;
		Require(team.Pending(), "Ember did not wait for a worker that the user paused");
		first.userStopped = false;
		first.pausedByTeam = true;
		Require(team.Pending(), "Ember did not wait for a worker that resumes by itself");
		first.pausedByTeam = false;
		first.status = "Done";
		Require(team.Pending(), "A satisfied dependency still blocked its workers");
		team.workers[1]->status = team.workers[2]->status = "Done";
		Require(!team.Pending(), "Finished assignments kept the team open");
	}

	void CheckImageGeneration()
	{
		Profile active;
		active.id = "lead";
		active.model = "new-model-without-catalog-details";
		ImageOptions defaults;
		Require(!ResolveImageOptions(defaults, &active).empty(), "Automatic generation enabled without an API key");
		active.hasKey = true;
		defaults.count = 2;
		defaults.quality = "high";
		defaults.transparent = true;
		auto selected = defaults;
		Require(ResolveImageOptions(selected, &active).empty() && selected.native == ImageRoute::Responses && selected.profile == active.id &&
			selected.model == active.model && defaults.profile.empty(), "Automatic images did not use Ember's active API model");
		ImageOptions custom;
		custom.profile = "local";
		custom.model = "art.safetensors";
		custom.comfy = true;
		Require(ResolveImageOptions(custom, &active).empty() && !custom.Automatic() && custom.profile == "local" &&
			custom.comfy && custom.model == "art.safetensors", "Automatic images replaced an explicit provider");
		custom.model.clear();
		Require(ResolveImageOptions(custom, &active).empty() && !custom.Automatic() && custom.model.empty(),
			"Incomplete image setup silently changed providers");
		active.provider = Provider::ChatGPT;
		Require(!ResolveImageOptions(defaults, &active).empty() && defaults.profile.empty(),
			"ChatGPT sign-in enabled a paid image tool");
		active.provider = Provider::LMStudio;
		active.hasKey = false;
		auto catalog = std::make_shared<Models>();
		ReadModels(active.provider, R"json({"data":[
			{"id":"studio-vision","input_modalities":["image"],"output_modalities":["text"]},
			{"id":"studio-input","modalities":{"input":["text","image"]}},
			{"id":"studio-unknown"},
			{"id":"studio-disabled-tool","supported_tools":[{"type":"image_generation","supported":false}]},
			{"id":"studio-tools","supported_tools":[{"type":"image_generation"}]},
			{"id":"studio-images","supported_endpoints":["/v1/images/generations"]},
			{"id":"studio-art","modalities":{"output":["image","text"]}},
			{"id":"studio-denied","capabilities":{"image_generation":{"supported":false}}}
		]})json", *catalog);
		active.models = catalog;
		active.model = "studio-vision";
		Require(!ResolveImageOptions(defaults, &active).empty(), "Image input enabled generation on a text-only model");
		active.model = "studio-denied";
		Require(!ResolveImageOptions(defaults, &active).empty(), "Disabled image generation was ignored");
		active.model = "studio-input";
		Require(active.ImageGeneration() == ImageRoute::Unsupported, "Image input alone enabled generation");
		active.model = "studio-disabled-tool";
		Require(active.ImageGeneration() == ImageRoute::Unsupported, "An explicitly disabled image tool was used");
		active.model = "studio-unknown";
		Require(active.GetModelInfo().imageRoute == ImageRoute::Unknown && active.ImageGeneration() == ImageRoute::Chat,
			"A sparse catalog claimed verified support or blocked an image-specific request");
		active.model = "studio-tools";
		Require(active.ImageGeneration() == ImageRoute::Responses, "A hosted image tool required a specific provider");
		active.model = "studio-images";
		Require(active.ImageGeneration() == ImageRoute::Images, "The model's dedicated image endpoint was ignored");
		active.model = "studio-art";
		auto chatOptions = defaults;
		Require(ResolveImageOptions(chatOptions, &active).empty() && chatOptions.native == ImageRoute::Chat &&
			chatOptions.model == active.model, "An unfamiliar local image model did not resolve");

		Request request;
		request.input = "Make two icons";
		request.instructions = "Private chat instructions";
		request.image = selected;
		const auto png = Picture{1, 1, {255, 0, 0, 255}}.Png();
		request.attachments.push_back({"icon.png", "image/png", png});
		const auto body = NativeImageRequest(request);
		const auto& tool = body.at("tools").at(0);
		const auto& content = body.at("input").at(0).at("content");
		Require(body.at("model") == selected.model && body.at("store") == false && body.at("max_tool_calls") == 2 &&
			body.at("tool_choice").at("type") == "image_generation" && tool.at("type") == "image_generation" &&
			tool.at("quality") == "high" && tool.at("background") == "transparent" && tool.at("size") == defaults.size &&
			content.at(0).at("text") == request.input && content.at(1).at("image_url") == "data:image/png;base64," + Base64(png) &&
			!body.dump().contains(request.instructions), "Unexpected native image request");

		const Json completed = {{"type", "image_generation_call"}, {"status", "completed"}, {"result", Base64(png)}};
		const Json failed = {{"type", "image_generation_call"}, {"status", "failed"}, {"result", nullptr}};
		Result result;
		ReadNativeImages({{"output", Json::array({failed, completed, completed})},
			{"usage", {{"input_tokens", 4u}, {"output_tokens", 12u}, {"total_tokens", 16u}}}}, result);
		Require(result.usage.input == 4 && result.usage.output == 12 && result.usage.reportedTotal == 16,
			"Native image token usage was lost");
		Require(result.files.size() == 2 && result.files.front().bytes == png && result.files.back().name == "Image 2.png",
			"Native image results did not produce the expected Vault files");
		Result unmetered;
		ReadNativeImages({{"output", Json::array({completed})}, {"usage", {{"input_tokens", nullptr}, {"output_tokens", 12u}}}}, unmetered);
		Require(unmetered.files.size() == 1 && !unmetered.usage.input && unmetered.usage.output == 12,
			"An empty usage field discarded a generated image");
		request.image = chatOptions;
		const auto chatBody = NativeImageRequest(request);
		const auto& parts = chatBody.at("messages").at(0).at("content");
		Require(chatBody.at("modalities") == Json::array({"image"}) && parts.at(1).at("image_url").at("url") ==
			"data:image/png;base64," + Base64(png) && !chatBody.dump().contains(request.instructions),
			"Multimodal request lost its reference or sent unrelated history");
		Result messages;
		const Json block = {{"type", "image"}, {"source", {{"type", "base64"}, {"data", Base64(png)}}}};
		ReadNativeImages({{"content", Json::array({block})}}, messages);
		Require(messages.files.size() == 1 && messages.files.front().bytes == png, "Image content block was lost");
		Require(GenerationPath(Provider::OpenCode, OpenCodeRoute::Go, ImageRoute::Chat) == "/inference/go/openai/v1/chat/completions" &&
			GenerationPath(Provider::OpenCode, OpenCodeRoute::Go, ImageRoute::Images, true) == "/inference/go/openai/v1/images/edits",
			"Image generation bypassed the selected billing route");
		Result empty;
		bool rejected = false;
		try
		{
			ReadNativeImages({{"output", Json::array({failed})}}, empty);
		}
		catch (const std::runtime_error&)
		{
			rejected = true;
		}
		Require(rejected && empty.files.empty(), "Failed image response appeared successful");
	}

	Json Command(const std::string& action, const Json& args)
	{
		return {{"action", action}, {"args", args}};
	}

	Json Batch(std::initializer_list<Json> commands)
	{
		auto steps = Json::array();
		for (const auto& command : commands) steps.push_back(command);
		return ScriptedModel::Call("engine_plan", {{"steps", steps}, {"windows", Json::array()}, {"follow_up", true}});
	}

	Profile LocalProfile(ModuleAI& ai, const ScriptedModel& model, const std::string& name, bool active)
	{
		Profile profile;
		profile.name = profile.model = name;
		profile.provider = Provider::LMStudio;
		profile.stream = false;
		profile.endpoint = model.Endpoint();
		Require(ai.Save(profile, {}, false, active).empty(), "Could not save local team test profile");
		return profile;
	}

	void WaitFor(const std::atomic<bool>& flag)
	{
		for (int i = 0; i < 500 && !flag; ++i)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
	}

	template<class Condition>
	void Pump(ModuleAI& ai, ChatSession& chat, Condition complete)
	{
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
		while (!complete())
		{
			ai.Update();
			chat.Sync();
			if (std::chrono::steady_clock::now() >= deadline)
			{
				auto& turn = chat.Current().turns.back();
				fprintf(stderr, "Lead %s %s\n", turn.error.c_str(), turn.messages.assistant.c_str());
				if (auto* team = chat.ActiveTeam())
				{
					for (auto& worker : team->workers)
						fprintf(stderr, "%s %s %s %s\n", worker->name.c_str(), worker->status.c_str(), worker->waitingFor.c_str(), worker->report.c_str());
				}
				throw std::runtime_error("Worker scheduling timed out");
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
	}

	void CheckVaultAccess(ModuleAI& ai, const Executor& editor, Permissions permissions)
	{
		int calls = 0, workerCalls = 0, inspections = 0;
		ScriptedModel model([&](const Json& posted)
		{
			const auto text = posted.at("messages").dump();
			const bool worker = text.contains("You are Spark");
			auto& count = worker ? workerCalls : calls;
			if (++count == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"assets", "team"}}});
			if (count == 2)
			{
				if (!worker && text.contains("Delegate this"))
				{
					return Batch({Command("spawn_agent", {{"role", "developer"}, {"task", "Take assets from the Vault."}}),
						Command("wait_team", Json::object())});
				}
				return Batch({Command("vault_inspect", {{"source", text.contains("Read notes") ? "Notes.txt" : "Cube.fbx"}})});
			}
			return ScriptedModel::Say("Done.");
		});
		LocalProfile(ai, model, "vault-lead", true);
		const auto developer = LocalProfile(ai, model, "vault-worker", false);
		ai.skills.developer.Select(&developer);
		Require(ai.SetPermissions(permissions).empty() && ai.SetApprovals({}).empty() && ai.Enable(true).empty(), "Vault setup failed");

		auto check = [&](ChatSession& chat, const char* prompt, bool expectPrompt)
		{
			calls = workerCalls = inspections = 0;
			chat.editor = editor;
			chat.editor.inspectVault = [&](Request& request, const Profile& profile, const std::string& path, const std::string& version)
			{
				editor.inspectVault(request, profile, path, version);
				++inspections;
			};
			chat.Current().draft = prompt;
			Require(chat.Send(), "Could not start the Vault task");
			auto waiting = [&]
			{
				auto* team = chat.ActiveTeam();
				return chat.Current().Waiting() || (team && team->Find("Spark") && team->Find("Spark")->chat.Waiting());
			};
			Pump(ai, chat, [&] { return waiting() || !chat.Current().Busy(); });
			Require(waiting() == expectPrompt && inspections == (expectPrompt ? 0 : 1), prompt);
			if (waiting()) chat.Stop();
		};
		ChatSession lead(ai);
		check(lead, "Take assets from the Vault.", false);
		check(lead, "Set up a new level.", true);
		ChatSession worker(ai);
		check(worker, "Delegate this. Use models from the shared Vault.", false);
		Require(workerCalls >= 3, "The delegated Vault inspection did not reach the worker");
		ChatSession unrequested(ai);
		check(unrequested, "Delegate this.", true);
		ChatSession document(ai);
		check(document, "Get assets from the Vault. Read notes.", true);
		Approvals policy;
		policy.overrides["vault_inspect"] = {Policy::Ask, true};
		Require(ai.SetApprovals(policy).empty(), "Could not set the Vault override");
		ChatSession forced(ai);
		check(forced, "Take assets from the Vault.", true);
		puts("PASS task-scoped Vault asset requests, delegated inspections, documents and explicit overrides");
	}
}

// Run in the disposable --ember-team-test project with two independent loopback providers.
void EmberTeamTest(Application& app, const Ember::Executor& editor)
{
	using namespace Ember;
	struct FrameRate
	{
		float previous = ImGui::GetIO().Framerate;
		~FrameRate() { ImGui::GetIO().Framerate = previous; }
	} rate;
	ImGui::GetIO().Framerate = 60;
	CheckWebResearch();
	CheckTeamProgress();
	CheckImageGeneration();
	const auto project = fs::current_path() / "TeamSession";
	fs::create_directories(project);
	const std::string file = "Assets/TeamFixture.cs";
	std::atomic<bool> leadEdited = false, overlap = false;
	std::atomic<bool> held = false, sceneSaved = false, searchStopped = false;
	int developerCalls = 0, leadCalls = 0, budgetCalls = 0;
	std::atomic<int> researcherCalls = 0;
	std::atomic<int> rounds = 0;
	ScriptedModel developer([&](const Json& posted)
	{
		const auto text = posted.at("messages").dump();
		if (text.contains("You are Cinder"))
		{
			if (!text.contains("assigned to Spark"))
				return Batch({Command("create_script", {{"path", file}, {"text", "WRONG OWNER"}})});
			return ScriptedModel::Say("Respected the other owner's script.");
		}
		if (text.contains("Work until paused"))
		{
			WaitFor(held);
			return ScriptedModel::Say("Finished before the pause.");
		}
		if (text.contains("Work through a save"))
		{
			WaitFor(sceneSaved);
			return ScriptedModel::Say("Survived the save.");
		}
		if (++developerCalls == 1)
		{
			WaitFor(leadEdited);
			overlap = leadEdited.load();
			return Batch({Command("create_script", {{"path", file}, {"text", "public class TeamFixture {}"}}),
				Command("save_code", {{"path", file}}), Command("share", {{"message", "Fixture saved"}, {"ready", true}}),
				Command("message_agent", {{"name", "Ember"}, {"message", "Ready for review"}})});
		}
		return ScriptedModel::Say("Implemented the script.");
	});
	const auto icon = Picture{1, 1, {0, 0, 255, 255}}.Png();
	std::atomic<int> imageRequests = 0;
	int artistCalls = 0, webLead = 0, webWorker = 0, unavailableCalls = 0;
	std::atomic<int> webRequests = 0;
	bool reviewedResearch = false;
	int soloChecks = 0, rosterChecks = 0, holdChecks = 0, renameChecks = 0, retryChecks = 0, busyChecks = 0, searchLead = 0, refusalChecks = 0;
	bool replacedWorker = false;
	ScriptedModel lead([&](const Json& posted)
	{
		const auto text = posted.at("messages").dump();
		if (posted.contains("web_search_options"))
		{
			++webRequests;
			const auto& query = posted.at("messages").back().at("content");
			if (query == "Check particle physics") return ScriptedModel::Say("Unverified prose from https://example.org/fake");
			if (query == "Busy provider question?") return Json{{"status", 503}};
			if (query == "Interrupted question?" && !searchStopped) WaitFor(searchStopped);
			if (query == "Interrupted question?" || query == "Second question?")
				return Json::parse(R"({"role":"assistant","content":"Use a second source.","annotations":[{"type":"url_citation","url_citation":{"url":"https://example.org/second","title":"Second"}}]})");
			Require(posted.at("messages").size() == 2 && !text.contains("PrivateFixture") && !posted.contains("tools") &&
				posted.at("messages").back().at("content") == "Public physics question?", "Private research payload");
			return Json::parse(R"({"role":"assistant","content":"Use a fixed timestep.","annotations":[{"type":"url_citation","url_citation":{"url":"https://example.org/physics","title":"Physics"}}]})");
		}
		if (text.contains("Solo roster check"))
		{
			if (++soloChecks == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team"}}});
			if (soloChecks == 2) return Batch({Command("team", Json::object()), Command("team", {{"name", "Spark"}})});
			return ScriptedModel::Say("Working alone.");
		}
		if (text.contains("Fresh worker check"))
		{
			if (text.contains("You are Spark")) return ScriptedModel::Say("First assignment verified.");
			if (text.contains("You are Cinder")) return ScriptedModel::Say("Replacement assignment verified.");
			if (++rosterChecks == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team"}}});
			if (rosterChecks == 2) return Batch({Command("team", Json::object()),
				Command("spawn_agent", {{"role", "researcher"}, {"task", "Check the first assignment"}}),
				Command("wait_team", Json::object())});
			if (!replacedWorker)
			{
				if (!text.contains("First assignment verified.")) return Batch({Command("wait_team", Json::object())});
				replacedWorker = true;
				return Batch({Command("control_agent", {{"name", "Spark"}, {"action", "close"}}),
					Command("team", Json::object()),
					Command("spawn_agent", {{"role", "researcher"}, {"task", "Check the replacement assignment"}}),
					Command("team", {{"name", "Spark"}}), Command("team", Json::object())});
			}
			return ScriptedModel::Say("Reviewed both reports.");
		}
		if (text.contains("Hold one worker"))
		{
			if (++holdChecks == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team"}}});
			if (holdChecks == 2) return Batch({Command("spawn_agent", {{"role", "developer"}, {"task", "Work until paused"}}),
				Command("spawn_agent", {{"role", "researcher"}, {"task", "Continue from Spark"}, {"depends", {"Spark"}}}),
				Command("control_agent", {{"name", "Spark"}, {"action", "pause"}}), Command("wait_team", Json::object())});
			return ScriptedModel::Say("Finished without the held worker.");
		}
		if (text.contains("Refuse one worker"))
		{
			if (text.contains("You are Spark")) return Batch({Command("hierarchy", Json::object())});
			if (++refusalChecks == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team", "scene"}}});
			if (refusalChecks == 2) return Batch({Command("spawn_agent", {{"role", "researcher"}, {"task", "Read the tree"}}),
				Command("wait_team", Json::object())});
			if (!text.contains("access was denied")) return Batch({Command("wait_team", Json::object())});
			return ScriptedModel::Say("Reported the refusal.");
		}
		if (text.contains("Rename the scene"))
		{
			if (++renameChecks == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team", "scene"}}});
			if (renameChecks == 2) return Batch({Command("spawn_agent", {{"role", "developer"}, {"task", "Work through a save"}}),
				Command("team", Json::object()), Command("save_scene", {{"path", "Assets/Scenes/TeamCopy.sc"}}),
				Command("wait_team", Json::object())});
			if (!text.contains("Survived the save.") && renameChecks < 6) return Batch({Command("wait_team", Json::object())});
			return ScriptedModel::Say("Reviewed the renamed scene.");
		}
		if (text.contains("Repeat a stopped search"))
		{
			if (text.contains("You are Spark"))
			{
				if (!text.contains("Use a second source.") && ++retryChecks <= 2)
					return Batch({Command("search_web", {{"query", "Interrupted question?"}})});
				return ScriptedModel::Say(text.contains("Use a second source.") ? "Found the second source." : "Lost the search.");
			}
			if (text.contains("the second source.") || text.contains("Lost the search.")) return ScriptedModel::Say("Reviewed the search.");
			if (++searchLead == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team", "research"}}});
			if (searchLead == 2) return Batch({Command("spawn_agent", {{"role", "researcher"}, {"task", "Search twice"}}),
				Command("wait_team", Json::object())});
			return Batch({Command("wait_team", Json::object())});
		}
		if (text.contains("BusyFixture"))
		{
			if (++busyChecks == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"research"}}});
			if (busyChecks == 2) return Batch({Command("search_web", {{"query", "Busy provider question?"}}),
				Command("search_web", {{"query", "Second question?"}})});
			return ScriptedModel::Say(text.contains("Use a second source.") ? "Recovered from a busy provider." : "Gave up on the web.");
		}
		if (text.contains("UnavailableFixture"))
		{
			if (++unavailableCalls == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"research"}}});
			if (unavailableCalls == 2) return Batch({Command("search_web", {{"query", "Check particle physics"}}),
				Command("search_web", {{"query", "A different question"}})});
			Require(text.contains("Web research is disabled") && !text.contains("Unverified prose") &&
				!posted.at("tools").dump().contains("search_web"), "A failed web tool remained available or returned fabricated sources");
			return ScriptedModel::Say("Continuing locally.");
		}
		if (text.contains("PrivateFixture"))
		{
			if (text.contains("You are Spark"))
			{
				if (++webWorker == 1) return Batch({Command("search_web", {{"query", "Public physics question?"}})});
				Require(text.contains("fixed timestep") && text.contains("https://example.org/physics"), "Worker lost sources");
				return ScriptedModel::Say("Verified the physics example.");
			}
			if (++webLead == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team", "research"}}});
			if (webLead == 2) return Batch({Command("spawn_agent", {{"role", "researcher"}, {"task", "Check PrivateFixture"}}),
				Command("wait_team", Json::object())});
			if (!reviewedResearch)
			{
				// wait_team can return an assignment or progress update before the worker's report.
				if (!text.contains("Verified the physics example.")) return Batch({Command("wait_team", Json::object())});
				reviewedResearch = true;
				return Batch({Command("control_agent", {{"name", "Spark"}, {"action", "close"}}),
					Command("search_web", {{"query", "public  physics question"}}),
					Command("search_web", {{"query", "Another question"}})});
			}
			Require(text.contains("fixed timestep") && text.contains("Team web limit reached"), "Shared result or limit absent");
			return ScriptedModel::Say("See [Physics](https://example.org/physics).");
		}
		if (posted.contains("modalities") && posted.at("modalities") == Json::array({"image"}) && posted.at("model") == "lead")
		{
			++imageRequests;
			const Json image = {{"type", "image_url"}, {"image_url", {{"url", "data:image/png;base64," + Base64(icon)}}}};
			return Json{{"role", "assistant"}, {"images", Json::array({image})}};
		}
		if (text.contains("Assign artwork"))
		{
			if (++artistCalls == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team"}}});
			if (artistCalls == 2) return Batch({Command("spawn_agent", {{"role", "developer"}, {"task", "Draw one icon"}, {"image", true}}),
				Command("wait_team", Json::object())});
			return ScriptedModel::Say("Reviewed the artwork.");
		}
		if (text.contains("Check shared allowance"))
		{
			if (text.contains("You are Spark")) return ScriptedModel::Say("Resumed within the new allowance.");
			if (++budgetCalls == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team"}}});
			if (budgetCalls == 2) return Batch({Command("spawn_agent", {{"role", "researcher"}, {"task", "Check the allowance"}}),
				Command("wait_team", Json::object())});
			return ScriptedModel::Say("Reviewed the allowance.");
		}
		if (text.contains("You are Spark"))
		{
			if (++researcherCalls == 1) return Batch({Command("create_node", {{"name", "ShouldNeverExist"}})});
			if (researcherCalls == 2) return Batch({Command("spawn_agent", {{"role", "developer"}, {"task", "Nested"}})});
			return Batch({Command("hierarchy", Json::object())});
		}
		if (text.contains("You are Flare"))
		{
			if (!text.contains("public class TeamFixture"))
				return Batch({Command("read_code", {{"path", file}})});
			return ScriptedModel::Say("Verified the fixture.");
		}
		if (text.contains("Only inspect this scene"))
		{
			if (++rounds == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team", "scene"}}});
			if (rounds == 2) return Batch({Command("spawn_agent", {{"role", "researcher"}, {"task", "Read only."}}),
				Command("wait_team", Json::object())});
			return ScriptedModel::Say("Stopped as instructed.");
		}
		if (++leadCalls == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team", "code", "scene"}}});
		if (leadCalls == 2)
		{
			return Batch({Command("spawn_agent", {{"role", "developer"}, {"task", "Write fixture"}, {"resources", {file}}}),
				Command("create_node", {{"name", "TeamTestRoot"}, {"kind", "spatial"}}),
				Command("add_component", {{"node", "TeamTestRoot"}, {"component", "light"}}),
				Command("create_node", {{"name", "TeamTestUI"}, {"kind", "ui"}, {"preset", "Canvas"}}),
				Command("spawn_agent", {{"role", "developer"}, {"task", "Check resource ownership"}}),
				Command("spawn_agent", {{"role", "reviewer"}, {"task", "Verify the fixture"}, {"depends", {"Spark"}}}),
				Command("wait_team", Json::object())});
		}
		return ScriptedModel::Say("Reviewed results.");
	});
	ModuleAI ai(&app, project / "TestPreferences");
	ai.Init();
	LocalProfile(ai, lead, "lead", true);
	const auto coder = LocalProfile(ai, developer, "developer", false);
	ai.skills.developer.Select(&coder);
	ai.skills.concurrency = 1;
	Permissions permissions = 0;
	for (const auto& panel : panels) permissions |= panel.bit;
	Approvals policy;
	policy.overrides["save_code"] = {Policy::Ask, true};
	Require(ai.SetPermissions(permissions).empty() && ai.SetApprovals(policy).empty() && ai.Enable(true).empty(), "Team setup failed");
	ChatSession chat(ai);
	chat.editor = editor;
	chat.OpenVault(project);
	chat.Current().archiveNumber = 900;
	bool recorded = false;
	chat.editor.record = [&](const Conversation& parent, const Step& step, bool begin)
	{
		Require(&parent == &chat.Current(), "Worker split the undo group");
		if (step.action == "create_node" && !begin && step.actor == parent.id) leadEdited = true;
		if (step.workerName == "Spark" && step.action == "save_code") recorded = true;
		if (step.action == "save_scene" && !begin) sceneSaved = true;
		if (editor.record) editor.record(parent, step, begin);
	};
	chat.Current().draft = "Delegate the script while creating the scene.";
	Require(chat.Send(), "Could not start the team");
	Pump(ai, chat, [&]
	{
		auto* team = chat.ActiveTeam();
		return !chat.Current().Busy() || (team && team->workers.size() == 3 && team->Find("Spark")->chat.Waiting() &&
			!team->Find("Cinder")->Active() && team->Find("Cinder")->status != "Queued");
	});
	auto* team = chat.ActiveTeam();
	Require(team && team->workers.size() == 3 && overlap && !recorded, "Lead did not work alongside a developer awaiting approval");
	Require(team->Find("Flare")->status == "Queued", "Dependency ran before its milestone");
	auto& other = *team->Find("Cinder");
	if (other.status != "Done") fprintf(stderr, "Cinder %s: %s\n", other.status.c_str(), other.report.c_str());
	Require(other.changes.empty() && other.report.contains("Respected"), "Conflicting developer changed the script");
	const auto beforeSave = chat.Current().TeamTimes();
	Require(beforeSave[size_t(Activity::Program)] && beforeSave[size_t(Activity::Construct)] &&
		beforeSave[size_t(Activity::Approval)], "Missing developer, lead or approval time");
	Require(chat.SaveVault(), "Could not persist workers");
	{
		ChatSession restored(ai);
		restored.OpenVault(project);
		const auto saved = restored.Current().TeamTimes();
		Require(saved[size_t(Activity::Program)] == beforeSave[size_t(Activity::Program)] &&
			saved[size_t(Activity::Approval)] >= beforeSave[size_t(Activity::Approval)] &&
			saved == restored.Current().TeamTimes(), "Restored activity timers changed or lost values");
		auto* snapshot = restored.ActiveTeam();
		Require(snapshot && snapshot->workers.size() == 3 && snapshot->Find("Spark")->status == "Paused" &&
			!snapshot->Find("Spark")->chat.Busy() && restored.Current().task && restored.Current().task->state == Checklist::Paused &&
			restored.Current().access.grants.empty(), "Reopened team retained executable work or approval");
	}
	chat.WorkerApproval("Spark", true);
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(team->closed && recorded && team->Find("Spark")->status == "Done" && team->Find("Flare")->report.contains("Verified") &&
		team->board.contains("Fixture saved") && GameFiles::Read(file).contains("class TeamFixture"), "Worker results were lost");
	const auto& turn = chat.Current().turns.back();
	Require(turn.archived && turn.archived->requests == turn.requests && turn.requests > 6 &&
		turn.usage.Total() == 1100ULL * turn.requests, "Worker requests or tokens counted incorrectly");
	Require(editor.authoredScene().contains("TeamTestUI") && editor.authoredScene().contains("TeamTestRoot"), "Lead scene or UI edit missing");
	const auto completed = chat.Current().TeamTimes();
	Require(completed[size_t(Activity::Save)] && completed[size_t(Activity::ReadCode)] &&
		completed[size_t(Activity::Wait)], "Completed team lost saved code, review or waiting time");
	Require(chat.ArchiveConversation(), "Could not archive team");
	Require(chat.Current().TeamTimes() == ActivityTimes{}, "New conversation inherited old activity time");
	puts("PASS shared activity time, persisted timers and fresh conversation reset");
	const auto archive = chat.vault.ReadArchive(chat.vault.Archives().front());
	Require(Vault::Transcript(archive, false).contains("Verified the fixture") &&
		Vault::Transcript(archive, true).contains("Ready for review"), "Team archive omitted messages");
	puts("PASS lead and developer overlap, concurrent approvals, ownership, milestone, reviewer, usage, recovery and archive");

	ai.skills.automaticDelegation = false;
	chat.Current().draft = "/solo Solo roster check";
	Require(chat.Send(), "Could not check the solo roster");
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	const auto& solo = chat.Current().turns.back().plan.steps;
	Require(!chat.ActiveTeam() && !chat.Current().task && solo.size() == 2, "A solo roster check created a team or retried");
	for (const auto& step : solo)
	{
		Require(step.state == Step::Done && Json::parse(step.result).at("workers").empty() && !step.result.contains("spawn_agent"),
			"A solo roster check failed or encouraged delegation");
	}
	Require(chat.ArchiveConversation(), "Could not archive solo check");

	chat.Current().draft = "/delegate Fresh worker check";
	Require(chat.Send(), "Could not start fresh worker check");
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	team = chat.ActiveTeam();
	Require(team && team->closed && team->workers.size() == 2 && team->Find("Spark")->status == "Closed" &&
		team->Find("Cinder")->report == "Replacement assignment verified.", "Fresh delegation did not complete");
	int emptyChecks = 0;
	bool foundReport = false, foundReplacement = false;
	for (const auto& step : chat.Current().turns.back().plan.steps)
	{
		Require(step.state == Step::Done, "A roster check interrupted the batch");
		if (step.action != "team") continue;
		const auto result = Json::parse(step.result);
		const auto& workers = result.at("workers");
		if (workers.empty())
		{
			Require(step.result.contains("No active workers") && step.result.contains("spawn_agent"), "Missing delegation hint");
			++emptyChecks;
		}
		else if (step.args.contains("name")) foundReport = workers.front().at("report") == "First assignment verified.";
		else foundReplacement = workers.size() == 1 && workers.front().at("name") == "Cinder";
	}
	Require(emptyChecks == 2 && foundReport && foundReplacement, "Roster lost history or included a closed worker");
	Require(chat.ArchiveConversation(), "Could not archive fresh worker check");
	puts("PASS empty team checks, solo mode, same-batch delegation and replacement after closure");

	chat.Current().draft = "/delegate Hold one worker";
	Require(chat.Send(), "Could not start the held worker check");
	Pump(ai, chat, [&]
	{
		auto* workers = chat.ActiveTeam();
		if (workers && workers->Find("Spark") && workers->Find("Spark")->status == "Paused") held = true;
		return !chat.Current().Busy();
	});
	team = chat.ActiveTeam();
	Require(team && team->closed && team->Find("Spark")->status == "Cancelled" && team->Find("Cinder")->status == "Cancelled",
		"Ember could not finish without a worker that it paused");
	Require(chat.ArchiveConversation(), "Could not archive the held worker");
	puts("PASS Ember finishes without the workers that it paused and their dependents");

	Require(ai.SetRequestLimit(12).empty(), "Could not set a shared request limit");
	chat.Current().draft = "/delegate Only inspect this scene";
	Require(chat.Send(), "Could not start the reader");
	Pump(ai, chat, [&] { return researcherCalls >= 3 || !chat.Current().Busy(); });
	team = chat.ActiveTeam();
	Require(team && team->workers.size() == 1 && !editor.authoredScene().contains("ShouldNeverExist") &&
		team->Find("Spark")->changes.empty(), "Read-only or nested delegation restrictions failed");
	chat.Stop();
	Require(chat.Current().task && chat.Current().task->state == Checklist::Paused &&
		team->Find("Spark")->status == "Paused", "Stop did not pause the team");
	const auto paused = chat.Current().TeamTimes();
	Require(chat.ControlWorker("Spark", "cancel"), "Could not cancel paused worker");
	Require(paused == chat.Current().TeamTimes(), "Paused task kept counting time");
	const auto calls = researcherCalls.load();
	chat.Resume();
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(team->closed && team->Find("Spark")->status == "Cancelled" && researcherCalls == calls,
		"Resume restarted a cancelled worker");
	puts("PASS explicit delegation, read-only and nested delegation enforcement, pause and cancellation");

	Require(chat.ArchiveConversation(), "Could not archive cancelled worker");
	Require(ai.SetRequestLimit(3).empty(), "Could not lower the run limit");
	chat.Current().draft = "/delegate Check shared allowance";
	Require(chat.Send(), "Could not start the limited task");
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	team = chat.ActiveTeam();
	Require(team && chat.Current().task && chat.Current().task->state == Checklist::Paused &&
		chat.Current().task->runRequests == 3 && team->workers.size() == 1 &&
		team->Find("Spark")->status == "Paused" && team->Find("Spark")->requests == 0,
		"Request limit lost a worker or spent the lead reserve");
	Require(ai.SetRequestLimit(8).empty(), "Could not renew the run limit");
	chat.Resume();
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(team->closed && team->Find("Spark")->requests == 1 && team->Find("Spark")->status == "Done" &&
		team->Find("Spark")->report.contains("Resumed"), "Budget pause did not preserve the assignment");
	puts("PASS shared budget, reserved lead request and resuming queued work");

	Require(chat.ArchiveConversation(), "Could not archive the limited task");
	auto webModels = std::make_shared<Models>();
	ReadModels(ai.Active()->provider, R"({"data":[{"id":"lead","capabilities":{"web_search":true}}]})", *webModels);
	ai.RememberModels(*ai.Active(), webModels);
	policy.overrides["search_web"] = {Policy::Ask, true};
	Require(SupportsWeb(*ai.Active()) && ai.SetWebLimit(1).empty() && ai.SetRequestLimit(15).empty() &&
		ai.SetApprovals(policy).empty(), "Web fixture setup failed");
	chat.Current().draft = "/delegate Research PrivateFixture";
	Require(chat.Send(), "Could not start delegated research");
	Pump(ai, chat, [&]
	{
		auto* workers = chat.ActiveTeam();
		return !chat.Current().Busy() || (workers && workers->Find("Spark") && workers->Find("Spark")->chat.Waiting());
	});
	team = chat.ActiveTeam();
	Require(team && team->Find("Spark") && team->Find("Spark")->chat.Waiting() && !webRequests,
		"Worker web research bypassed approval or was unavailable");
	chat.WorkerApproval("Spark", true);
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	const auto& research = chat.Current().turns.front();
	Require(research.team && research.team->Find("Spark") && research.team->Find("Spark")->status == "Closed" &&
		research.team->Find("Spark")->report.contains("Verified the physics example."), "Closing Spark lost the worker report");
	Require(webRequests == 1 && research.webLimitReached && research.web.size() == 1 &&
		research.web.front().author == "Spark" && research.web.front().sources.size() == 1 &&
		research.messages.assistant.contains("[Physics]") && research.usage.Total() == 1100ULL * research.requests,
		"Shared research, deduplication, limit, follow-up or accounting failed");
	Require(chat.SaveVault(), "Could not persist web activity");
	{
		ChatSession restored(ai);
		restored.OpenVault(project);
		const auto& saved = restored.Current().turns.front();
		Require(saved.webLimitReached && saved.web.at(0).sources.at(0).url == "https://example.org/physics",
			"Web history lost the worker's source");
	}
	puts("PASS delegated web approval, shared limit, deduplication, citations, usage and persisted history");
	const auto previousArchives = chat.vault.Archives();
	Require(chat.ArchiveConversation(), "Could not archive research");
	const auto archives = chat.vault.Archives();
	const auto created = std::ranges::find_if(archives, [&](const std::string& id)
	{
		return !std::ranges::contains(previousArchives, id);
	});
	Require(created != archives.end(), "No web archive was created");
	const auto webArchive = chat.vault.ReadArchive(*created);
	Require(ReadWebHistory(webArchive.at("turns").front()).at(0).author == "Spark" &&
		Vault::Transcript(webArchive, true).contains("Web research by Spark"), "Archived web activity lost its author");
	policy.overrides["search_web"] = {Policy::Automatic, true};
	Require(ai.SetApprovals(policy).empty() && ai.SetWebLimit(0).empty(), "Could not reset the web limit");
	chat.Current().draft = "Research UnavailableFixture";
	Require(chat.Send(), "Could not start failed research");
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	const auto& unavailable = chat.Current().turns.front();
	Require(webRequests == 2 && unavailable.web.size() == 1 && unavailable.web.front().sources.empty() &&
		unavailable.messages.assistant == "Continuing locally.", "Uncited research retried or blocked completion");
	Require(chat.ArchiveConversation(), "Could not archive unavailable research");
	puts("PASS missing citations disable web access without retrying, switching or interrupting the task");
	chat.Current().draft = "Research BusyFixture";
	Require(chat.Send(), "Could not start research on a busy provider");
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(chat.Current().turns.back().messages.assistant == "Recovered from a busy provider.",
		"One failed request disabled web research for the whole task");
	Require(chat.ArchiveConversation(), "Could not archive the busy provider");
	chat.Current().draft = "/delegate Repeat a stopped search";
	const int searches = webRequests;
	Require(chat.Send(), "Could not start the stopped search");
	Pump(ai, chat, [&] { return webRequests > searches || !chat.Current().Busy(); });
	Require(chat.ControlWorker("Spark", "cancel") && chat.ControlWorker("Spark", "retry"), "Could not restart the search");
	searchStopped = true;
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(webRequests == searches + 2 && chat.ActiveTeam()->Find("Spark")->report == "Found the second source.",
		"A stopped search was reused as an answer");
	Require(chat.ArchiveConversation(), "Could not archive the stopped search");
	puts("PASS web research recovers from a busy provider and repeats a stopped search");
	auto catalog = std::make_shared<Models>();
	ReadModels(ai.Active()->provider, R"({"data":[{"id":"lead","output_modalities":["image","text"]}]})", *catalog);
	ai.RememberModels(*ai.Active(), catalog);
	{
		ModuleAI loaded(&app, project / "TestPreferences");
		loaded.Init();
		Require(loaded.Active() && loaded.Active()->GetModelInfo().imageRoute == ImageRoute::Chat,
			"Discovered image capability did not survive reloading the active model");
	}
	policy.overrides["generate_image"] = {Policy::Automatic, true};
	Require(ai.SetApprovals(policy).empty(), "Could not enable fixture image generation");
	chat.Current().draft = "/image Draw a blue icon";
	Require(chat.Send(), "Could not start automatic image generation");
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(imageRequests == 1 && chat.Current().turns.back().generated.size() == 1 &&
		chat.Current().turns.back().usage.Total() == 1100, "Automatic chat image was not delivered and accounted for");
	Require(chat.ArchiveConversation(), "Could not archive image request");
	chat.Current().draft = "/delegate Assign artwork";
	Require(chat.Send(), "Could not start delegated image generation");
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	team = chat.ActiveTeam();
	Require(team && team->closed && imageRequests == 2 && team->workers.size() == 1 && team->workers.front()->status == "Done" &&
		!team->workers.front()->chat.turns.back().generated.empty(), "Worker did not use Ember's active image model");
	Require(chat.ArchiveConversation(), "Could not archive the artist");
	puts("PASS automatic local model discovery, persistence and image generation for Ember and workers");

	policy.overrides["generate_image"] = {Policy::Ask, true};
	Require(ai.SetApprovals(policy).empty(), "Could not set image approval");
	chat.Current().draft = "/image Draw a yellow icon";
	Require(chat.Send(), "Could not start image approval");
	Pump(ai, chat, [&] { return chat.Current().Waiting() || !chat.Current().Busy(); });
	Require(chat.Current().Waiting() && imageRequests == 2, "Native images bypassed approval");
	catalog = std::make_shared<Models>();
	ReadModels(ai.Active()->provider, R"({"data":[{"id":"lead","output_modalities":["text"]}]})", *catalog);
	ai.RememberModels(*ai.Active(), catalog);
	chat.Approve(true);
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	Require(imageRequests == 2 && chat.Current().turns.back().requests == 0 &&
		chat.Current().turns.back().error.contains("connection changed"), "A changed image route reused stale approval");
	Require(chat.ArchiveConversation(), "Could not archive the changed connection");
	chat.Current().draft = "/image Draw a red icon";
	Require(chat.Send() && chat.Current().turns.back().error.contains("Image Generation") &&
		chat.Current().turns.back().requests == 0 && !chat.Current().job,
		"Unsupported automatic image request reached a provider");
	ImageOptions custom;
	custom.profile = coder.id;
	custom.model = "icon-model";
	Require(ai.SetImages(custom).empty() && chat.Send(true),
		"Could not retry with an explicit image profile");
	Pump(ai, chat, [&] { return chat.Current().Waiting() || !chat.Current().Busy(); });
	const auto& imageTurn = chat.Current().turns.back();
	Require(chat.Current().Waiting() && imageTurn.requests == 0 && imageTurn.plan.steps.size() == 1 &&
		imageTurn.plan.steps.front().args.at("server") == coder.endpoint &&
		imageTurn.plan.steps.front().args.at("workflow") == "Images API" && imageTurn.modelName == custom.model,
		"Image retry skipped approval or changed providers");
	chat.Approve(false);
	puts("PASS automatic image routing, native image requests and results, explicit provider retry and approval");

	Require(chat.ArchiveConversation(), "Could not archive the image retry");
	Require(ai.SetPermissions(permissions & ~Access::Hierarchy).empty(), "Could not withdraw a permission");
	chat.Current().draft = "/delegate Refuse one worker";
	Require(chat.Send(), "Could not start the refusal check");
	Pump(ai, chat, [&]
	{
		auto* workers = chat.ActiveTeam();
		return !chat.Current().Busy() || (workers && workers->Find("Spark") && workers->Find("Spark")->chat.Waiting());
	});
	chat.WorkerApproval("Spark", false);
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	const auto& refused = chat.Current().turns.back();
	Require(chat.ActiveTeam()->Find("Spark")->status == "Failed" && !refused.plan.blocked &&
		refused.messages.assistant == "Reported the refusal.", "Refusing a window to one worker stopped Ember");
	chat.CancelTask();
	Require(ai.SetPermissions(permissions).empty() && chat.ArchiveConversation(), "Could not archive the refusal check");
	puts("PASS refusing a window to one worker leaves Ember working");

	policy.overrides["save_scene"] = {Policy::Automatic, true};
	Require(ai.SetApprovals(policy).empty(), "Could not allow scene saves");
	chat.Current().draft = "/delegate Rename the scene";
	Require(chat.Send(), "Could not start the scene check");
	Pump(ai, chat, [&] { return !chat.Current().Busy(); });
	team = chat.ActiveTeam();
	Require(sceneSaved && team && team->closed && team->Find("Spark")->report == "Survived the save.",
		"Saving the scene under another path stopped a worker");
	puts("PASS workers continue after Ember saves the scene under another path");
	CheckVaultAccess(*app.editor->ai, editor, permissions);
}
