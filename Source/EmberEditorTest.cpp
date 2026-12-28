#include "Loggs.h"
#include "Application.h"
#include "EmberClaudeCode.h"
#include "EmberProtocol.h"
#include "EmberPreview.h"
#include "Renderer.h"
#include "ModuleEditor.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"
#include "WindowCodeEditor.h"
#include "WindowConsole.h"
#include "WindowAIChat.h"
#include "WindowDocs.h"
#include "WindowGame.h"
#include "Authoring.h"
#include "ModuleResources.h"
#include "ModuleScene.h"
#include "ModuleCamera3D.h"
#include "GameObject.h"
#include "ComponentTransform.h"
#include "ResourceMesh.h"
#include "ResourceModel.h"
#include "ProjectCatalog.h"
#include "GameConfig.h"
#include "ComponentMeshRenderer.h"
#include "ProjectHistory.h"
#include "ShaderFormat.h"

namespace
{
	void TestClaudeCode(Application& app)
	{
		using namespace Ember;
		auto require = [](bool ok, const char* message)
		{
			if (!ok) throw std::runtime_error(message);
		};
		const auto directory = std::filesystem::current_path() / "TestClaudeProfiles";
		Profile profile;
		profile.name = "Claude test";
		profile.provider = Provider::Anthropic;
		profile.endpoint = DefaultEndpoint(profile.provider);
		profile.model = "claude-test";
		Request request;
		request.input = "Inspect the scene\nwith the supplied tools.";
		request.history.push_back({"Question", "Answer"});
		request.tools.push_back({"inspect", "Read the scene", {{"type", "object"}}});
		const auto api = Json::parse(Encode(profile, request));
		require(GenerationPath(profile.provider) == "/v1/messages" && api.at("tools").at(0).contains("input_schema") &&
			api.at("messages").size() == 3, "Anthropic Messages API changed");
		{
			ModuleAI ai(&app, directory);
			ai.Init();
			require(ai.Save(profile, {}, false).empty(), "Failed to save Anthropic profile");
			profile.provider = Provider::ClaudeCode;
			profile.model = "default";
			require(KeyProvider(profile.provider) == Provider::Anthropic && UsesPlan(profile.provider) &&
				!ai.Save(profile, "invalid", false).empty(), "Claude Code accepted an Ember API key");
			require(ai.Save(profile, {}, false).empty(), "Failed to switch to Claude Code");
		}
		{
			ModuleAI ai(&app, directory);
			ai.Init();
			require(ai.Active() && ai.Active()->provider == Provider::ClaudeCode && ai.Active()->model == "default" &&
				!ai.Active()->hasKey, "Claude Code profile did not survive reload");
			profile.provider = Provider::Anthropic;
			profile.model = "claude-test";
			require(ai.Save(profile, {}, false).empty() && ai.Active()->provider == Provider::Anthropic, "Cannot return to API key mode");
		}

		Json account{{"loggedIn", true}, {"apiProvider", "firstParty"}, {"authMethod", "claude.ai"}};
		ClaudeCode::CheckAccount(account);
		for (auto method : {"none", "api_key", "api_key_helper", "third_party", "oauth_token"})
		{
			account["authMethod"] = method;
			account["loggedIn"] = std::string_view(method) != "none";
			bool refused = false;
			try
			{
				ClaudeCode::CheckAccount(account);
			}
			catch (const std::runtime_error&)
			{
				refused = true;
			}
			require(refused, "Unexpected Claude Code billing source accepted");
		}
		const auto models = ClaudeCode::ReadModels(Json::parse(R"json({"type":"control_response","response":{"subtype":"success","response":{"models":[
			{"value":"default","resolvedModel":"claude-opus-5-6","displayName":"Default (recommended)","supportedEffortLevels":["low","high","unknown"]},
			{"value":"opus","resolvedModel":"claude-opus-5-6","displayName":"Opus","supportedEffortLevels":["low","high"]},
			{"value":"haiku","resolvedModel":"claude-haiku-4-5-20251001","displayName":"Haiku"},
			{"value":"custom","displayName":"Custom model"},
			{"value":"--settings","resolvedModel":"claude-opus-5-6"}]}}})json"));
		require(models.size() == 4 && models.at("default").name == "Default (Opus 5.6)" && models.at("opus").name == "Opus 5.6" &&
			models.at("haiku").name == "Haiku 4.5" && models.at("custom").name == "Custom model", "Claude Code models lost their versions");
		require(models.at("default").efforts == std::vector<std::string>{"low", "high"} && models.at("haiku").effortUnsupported &&
			models.at("default").listOrder < models.at("opus").listOrder, "Invalid Claude Code effort levels or order");
		require(ClaudeCode::ReadModels(Json::parse(R"({"type":"system"})")).empty(), "Claude Code models read from another message");
		request.feedback = "Correction";
		request.attachments.push_back({"test.png", "image/png", "abc"});
		auto line = ClaudeCode::Input(request);
		require(std::ranges::count(line, '\n') == 1, "Claude Code stdin requires one message");
		const auto content = Json::parse(line).at("message").at("content");
		auto context = Json::parse(content.at(0).at("text").get<std::string>());
		require(context.at("history").size() == 1 && context.at("input") == request.input &&
			context.at("correction") == request.feedback && context.at("editor_tools").at(0).at("name") == "inspect" &&
			content.at(1).at("source").at("data") == "YWJj", "Claude Code lost request context");
		auto reply = Json::parse(R"({"type":"result","subtype":"success","is_error":false,
			"usage":{"input_tokens":10,"cache_read_input_tokens":4,"cache_creation_input_tokens":2,"output_tokens":5},
			"structured_output":{"text":"Inspecting","calls":[{"name":"inspect","arguments_json":"{\"id\":2}"}]}})");
		Result result;
		ClaudeCode::ReadResult(reply, request, result);
		require(result.calls.size() == 1 && result.calls.front().arguments.at("id") == 2 &&
			result.usage.input == 16 && result.usage.output == 5 && !result.cost, "Invalid Claude Code action or usage");
		auto& calls = reply.at("structured_output").at("calls");
		for (const auto& invalid : {Json{{"name", "Bash"}, {"arguments_json", "{}"}}, Json{{"name", "inspect"}, {"arguments_json", "[]"}}})
		{
			calls.push_back(invalid);
			Result rejected;
			bool refused = false;
			try
			{
				ClaudeCode::ReadResult(reply, request, rejected);
			}
			catch (const InvalidReply&)
			{
				refused = true;
			}
			require(refused && rejected.calls.empty(), "Claude Code accepted part of an invalid action list");
			calls.erase(calls.end() - 1);
		}
		printf("Claude Code profiles, login checks, context, actions and usage passed\n");
	}

	void TestChatGPTProtocol()
	{
		using namespace Ember;
		Profile profile;
		profile.model = "gpt-test";
		profile.stream = false;
		profile.maxTokens = 500;
		Request request;
		request.input = "Inspect the scene";
		request.tools.push_back({"inspect", "Read the scene", {{"type", "object"}}});
		const auto keyed = Json::parse(Encode(profile, request));
		if (keyed.at("stream") != false || keyed.at("input") != request.input || keyed.at("max_output_tokens") != 500 ||
			keyed.at("tools").at(0).at("type") != "function") throw std::runtime_error("OpenAI API key request changed.");

		profile.provider = Provider::ChatGPT;
		profile.chatGPTAccount = "first";
		auto other = profile;
		other.model = "another-model";
		if (!SameConnection(profile, other)) throw std::runtime_error("Changing models discarded the connection.");
		other.chatGPTAccount = "second";
		if (SameConnection(profile, other)) throw std::runtime_error("Different accounts shared a model list.");

		profile.temperature = 1;
		const auto plan = Json::parse(Encode(profile, request));
		const auto& group = plan.at("tools").at(0);
		if (plan.at("stream") != true || plan.at("store") != false || plan.contains("temperature") ||
			plan.contains("max_output_tokens") || plan.at("input").at(0).at("content") != request.input ||
			group.at("type") != "namespace" || group.at("tools").at(0).at("name") != "inspect" ||
			GenerationPath(profile.provider) != "/v1/responses") throw std::runtime_error("Invalid ChatGPT plan request.");

		Models models;
		ReadModels(profile.provider, R"({"models":[{"visibility":"hide","slug":"private"},
			{"visibility":"list","slug":"gpt-test","display_name":"Example","context_window":64000,
			"supported_reasoning_levels":[{"effort":"high"}]},{"visibility":"list","slug":"a-second-model"}]})", models);
		profile.models = std::make_shared<Models>(models);
		if (models.size() != 2 || profile.ListedModels().front()->first != profile.model || models.at(profile.model).name != "Example" ||
			models.at(profile.model).efforts != std::vector<std::string>{"high"}) throw std::runtime_error("Invalid ChatGPT model list.");

		Result result;
		Decoder decoder(profile, result, [](const auto&) {});
		decoder.Feed("data: {\"type\":\"response.completed\",\"response\":{\"output\":[");
		decoder.Feed(R"({"type":"function_call","namespace":"ember","name":"inspect","call_id":"c","arguments":"{}"}]}})");
		decoder.Finish();
		if (result.calls.size() != 1 || result.calls.front().name != "inspect") throw std::runtime_error("Missing ChatGPT action.");
	}

	void TestEmberRecovery()
	{
		using namespace Ember;
		auto check = [](bool ok, const char* message)
		{
			if (!ok) throw std::runtime_error(message);
		};
		Conversation chat;
		chat.task.emplace();
		chat.task->items.push_back({"Well", "working"});
		auto& initial = chat.turns.emplace_back();
		initial.messages.user = "Build a well";
		auto& next = chat.turns.emplace_back();
		next.continuation = true;
		auto& steps = next.plan.steps;
		steps = {{"save_code", {{"path", "Assets/Guide.shader"}}},
			{"material", {{"path", "Assets/Trace.material"}, {"shader", "Prism/Guide"}}}};
		steps[0].state = Step::Failed;
		steps[0].compilationFailed = true;
		steps[0].objective = "Well";
		steps[1].state = Step::Skipped;
		steps.push_back({"save_code", steps[0].args});
		steps.back().state = Step::Done;
		steps.back().result = Json("Compiled").dump();
		Request request;
		PrepareContext(request, chat, Profile{});
		check(request.input.contains("Prism/Guide") && request.input.contains("Trace.material") && request.input.contains("dependencyCompiled"),
			"Skipped binding disappeared after shader repair");
		steps[0].decision = "Denied";
		Request denied;
		PrepareContext(denied, chat, Profile{});
		check(!denied.input.contains("Prism/Guide"), "Denied work leaked into the repair queue");
		steps[0].decision.clear();
		auto repaired = steps[1];
		repaired.state = Step::Done;
		steps.push_back(repaired);
		Request finished;
		PrepareContext(finished, chat, Profile{});
		check(!finished.input.contains("Prism/Guide"), "Completed binding was still pending");

		bool diagnosed = false;
		try
		{
			ShaderFormat::Parse("Shader \"Guide\" {\n Blend Alpha\n ZWrite Off\n}", "Guide.shader");
		}
		catch (const std::runtime_error& error)
		{
			std::string_view message = error.what();
			diagnosed = message.contains("Guide.shader:2:") && message.contains("Blend SrcAlpha OneMinusSrcAlpha") && !message.contains("Alpha ZWrite");
		}
		check(diagnosed, "Shader error swallowed the following directive");
		puts("PASS Ember interrupted bindings and blend diagnostics");
	}

	void TestEmberDiscovery()
	{
		using namespace Ember;
		const auto catalogue = DiscoveryTool({}, true);
		auto groups = catalogue.parameters.at("properties").at("groups").at("items").at("enum");
		auto commands = [](const Tool& tool)
		{
			return tool.parameters.at("properties").at("steps").at("items").at("properties").at("action").at("enum");
		};
		ToolGroups all;
		DiscoverTools(all, {{"groups", groups}});
		const auto full = PlanTool(all, true);
		std::set<std::string> seen;
		for (const auto& group : all)
		{
			const auto tools = PlanTool({group}, true);
			const auto names = commands(tools);
			if (names.empty()) throw std::runtime_error("Empty Ember tool group " + group);
			for (const auto& name : names)
			{
				if (!seen.insert(name.get<std::string>()).second) throw std::runtime_error("Duplicate Ember command");
			}
		}
		if (seen.contains("window") || !seen.contains("read_archive") || !seen.contains("search_archives") || seen.contains("new_chat") || commands(full).size() != seen.size() || !DiscoveryTool(all).name.empty())
		{
			throw std::runtime_error("Incomplete Ember discovery catalogue");
		}
		if (!seen.contains("create_node") || seen.contains("create_object") || !full.description.contains("empty (no Transform)") ||
			!full.description.contains("spatial (default, with Transform)"))
		{
			throw std::runtime_error("Missing node creation guidance");
		}
		ToolGroups selected;
		DiscoverTools(selected, {{"groups", {"procedure", "research"}}});
		const auto partial = PlanTool(selected);
		if (partial.description.contains("create_node") || commands(partial).dump().contains("create_node"))
		{
			throw std::runtime_error("Undiscovered Ember command in tool definition");
		}
		const auto create = Json::parse(R"({"action":"create_node","args":{"name":"Box"}})");
		for (const char* prompt : {"Check Console", "Show me errors", "Take a screenshot of Scene", "Explain how to open Console", "Don't open the Console"})
		{
			Plan plan;
			if (WindowPrompt(prompt, plan) || !plan.windowRequests.empty()) throw std::runtime_error("Unsolicited layout permission.");
			Json open = {{"action", "window"}, {"args", {{"window", "Console"}, {"open", true}}}};
			ToolCall call{"", "engine_plan", {{"steps", Json::array({create, open})}, {"windows", Json::array()}, {"follow_up", false}}};
			try
			{
				AppendPlan(plan, {call}, &all);
				throw std::runtime_error("Unrequested window change accepted.");
			}
			catch (const InvalidReply&)
			{
				if (!plan.steps.empty()) throw std::runtime_error("Partially accepted an invalid batch.");
			}
		}
		const auto manual = commands(PlanTool(all));
		if (!Preflight("Run Play", true) || Preflight("Run Play") ||
			!std::ranges::contains(manual, "compile") || !std::ranges::contains(manual, "screenshot") ||
			!std::ranges::contains(manual, "logs") || !std::ranges::contains(manual, "publish_scripts"))
		{
			throw std::runtime_error("Auto-testing affected unrelated editor tools or permissions");
		}
		for (const auto* action : {"play", "tick", "resume", "pause", "stop", "game_state"})
		{
			if (std::ranges::contains(manual, action)) throw std::runtime_error("Disabled Play command advertised");
			Plan plan;
			Json command = {{"action", action}, {"args", Json::object()}};
			ToolCall call{"", "engine_plan", {{"steps", Json::array({create, command})}, {"windows", Json::array()}, {"follow_up", true}}};
			try
			{
				AppendPlan(plan, {call}, &all);
				throw std::runtime_error("Disabled Play command accepted");
			}
			catch (const InvalidReply& issue)
			{
				if (!std::string_view(issue.what()).contains("Auto-testing") || !plan.steps.empty() || plan.required) throw;
			}
		}
		puts("PASS Auto-testing blocks background Play and preserves compilation, logs and screenshots");
		const auto read = Json::parse(R"({"action":"search_docs","args":{"query":"Transform"}})");
		const auto nested = Json::parse(R"({"action":"procedure","args":{"steps":[{"action":"create_node","args":{"name":"Box"}}]}})");
		const auto delegated = Json::parse(R"({"action":"investigate","args":{"assignments":[{"task":"Review","reads":[{"action":"hierarchy","args":{}}]}]}})");
		for (const auto& step : {create, nested, delegated})
		{
			Plan plan;
			ToolCall call{"", "engine_plan", {{"steps", Json::array({read, step})}, {"windows", Json::array()}, {"follow_up", true}}};
			try
			{
				AppendPlan(plan, {call}, &selected);
				throw std::runtime_error("Undiscovered Ember command accepted");
			}
			catch (const InvalidReply& issue)
			{
				if (!std::string_view(issue.what()).contains("group scene") || !plan.steps.empty() || plan.required) throw;
			}
			auto expanded = selected;
			DiscoverTools(expanded, {{"groups", {"scene"}}});
			AppendPlan(plan, {call}, &expanded);
			if (plan.steps.size() != 2 || !(plan.required & Access::Hierarchy)) throw std::runtime_error("Discovery lost required access");
		}
		auto bytes = [](const Tool& tool)
		{
			return tool.name.size() + tool.description.size() + tool.parameters.dump().size();
		};
		printf("PASS Ember discovery: %zu commands, %zu groups, %zu catalogue bytes, %zu scene plan bytes, %zu full plan bytes\n",
			seen.size(), all.size(), bytes(catalogue), bytes(PlanTool({"scene"})), bytes(full));
	}

	void TestEmberPlanCorrections()
	{
		using namespace Ember;
		const ToolGroups groups = {"scene", "procedure"};
		const auto description = PlanTool(groups).description;
		if (!description.contains("2, 3, 4 or 12") || !description.contains("playOnAwake"))
		{
			throw std::runtime_error("Missing At or audio restrictions in the model's tools");
		}

		Plan plan;
		auto submit = [&](const Json& step)
		{
			const Json create = {{"action", "create_node"}, {"args", {{"name", "Car"}}}};
			const Json batch = {{"steps", Json::array({create, step})}, {"windows", Json::array()}, {"follow_up", true}};
			AppendPlan(plan, {{"", "engine_plan", batch}}, &groups);
		};
		auto reject = [&](const Json& step, std::initializer_list<std::string_view> expected)
		{
			try
			{
				submit(step);
				throw std::runtime_error("Accepted an invalid editor plan");
			}
			catch (const InvalidReply& issue)
			{
				const std::string_view message = issue.what();
				if (!plan.steps.empty() || plan.required || plan.followUp || !message.contains("steps[1]")) throw;
				for (auto part : expected)
				{
					if (!message.contains(part)) throw;
				}
			}
		};

		auto procedure = Json::parse(R"({"action":"procedure","args":{"steps":[
			{"for":"i","count":4,"steps":[
				{"action":"transform","args":{"node":"Car","position":[{"At":[[-4,0,4],"$i"]},0,0]}}
			]}
		]}})");
		reject(procedure, {"steps[0]", "i=3", "position", "At", "index 3", "0..2"});
		auto& lookup = procedure["args"]["steps"][0]["steps"][0]["args"]["position"][0]["At"];
		lookup = Json::array({{1, 2, 3, 4, 5}, 0});
		reject(procedure, {"At", "length 5", "2, 3, 4 or 12", "if"});
		lookup = Json::array({{"red", "blue"}, 0});
		reject(procedure, {"At", "numeric", "if"});
		lookup = Json::array({{1, 2}, 0.5});
		reject(procedure, {"At", "integer", "0.5", "0..1"});
		lookup = Json::array({{1, 2}, -1});
		reject(procedure, {"At", "index -1", "0..1"});

		auto audio = Json::parse(R"({"action":"audio","args":{"node":"Car","component":"AudioSource","properties":{"playOnStart":false}}})");
		reject(audio, {"playOnStart", "playOnAwake"});
		audio["args"]["properties"] = {{"playOnAwake", 1}};
		reject(audio, {"playOnAwake", "boolean"});
		audio["args"]["properties"] = {{"playlist", "Assets/Score.playlist"}};
		reject(audio, {"playlist", "AudioSource", "clip"});

		lookup = Json::array({{-4, 0, 4}, {{"%", {"$i", 3}}}});
		submit(procedure);
		const auto& moves = plan.steps.back().operations;
		if (moves.size() != 4 || moves[2].args.at("position")[0] != 4 || moves[3].args.at("position")[0] != -4)
		{
			throw std::runtime_error("Corrected At lookup did not compile as expected");
		}
		puts("PASS Ember procedure and audio correction guidance and atomic rejection");
	}

	void TestEmberProcedure(Application& app, Ember::Executor& api)
	{
		using namespace Ember;
		using Clock = std::chrono::steady_clock;
		auto& history = *ProjectHistory::current;
		auto check = [&](bool ok, const char* text)
		{
			if (!ok || !history.error.empty()) throw std::runtime_error(std::string(text) + " " + history.error);
		};
		const auto before = Scripts::Snapshot(app.scene->Authored());
		const auto program = Json::parse(R"({
			"steps":[
				{"let":"pitch","value":2},
				{"for":"z","count":10,"steps":[
					{"for":"x","count":10,"steps":[
						{"action":"create_node","args":{"kind":"mesh","folder":["Layout","Boxes"],"name":{"concat":["Box_","$z","_","$x"]}},"as":"box"},
						{"action":"bind_asset","args":{"node":"$box","component":"mesh","asset":"Packages/Primitives/cube.fbx"}},
						{"action":"transform","args":{"node":"$box","position":[{"-":[{"*":["$x","$pitch"]},9]},0,{"-":[{"*":["$z","$pitch"]},9]}]}}
					]}
				]}
			]})");
		Conversation chat;
		chat.id = 8100;
		chat.title = "Grid benchmark";
		chat.turns.emplace_back();
		auto execute = [&](Ember::Step& step)
		{
			step.actor = chat.id;
			api.ownership(chat, step, nullptr);
			api.record(chat, step, true);
			Json result;
			try
			{
				result = api.execute(step);
			}
			catch (...)
			{
				api.record(chat, step, false);
				throw;
			}
			api.record(chat, step, false);
			api.ownership(chat, step, &result);
			return result;
		};
		auto compile = [](const Json& steps)
		{
			Plan plan;
			AppendPlan(plan, {{"", "engine_plan", {{"steps", steps}, {"windows", Json::array()}, {"follow_up", true}}}});
			return plan;
		};
		auto scoped = compile(Json::parse(R"([{"action":"procedure","args":{"steps":[
			{"let":"x","value":0},
			{"for":"i","count":2,"steps":[
				{"if":{"==":["$i",0]},"steps":[{"let":"x","value":3},{"set":"x","value":4}]},
				{"action":"transform","args":{"node":"Column","position":["$x",0,0]}}
			]}
		]}}])"));
		const auto& moves = scoped.steps.front().operations;
		check(moves.size() == 2 && moves[0].args.at("position")[0] == 4 && moves[1].args.at("position")[0] == 0,
			"Conditional assignments must survive the branch but stay local to each loop iteration");
		auto verify = [&]
		{
			check(Scripts::Snapshot(app.scene->Authored()).size() == before.size() + 100, "Grid count");
			std::set<std::string> names;
			for (auto* object : app.scene->Authored()->children)
			{
				if (!object->name.starts_with("Box_")) continue;
				auto* mesh = object->GetComponent<ComponentMeshRenderer>(MESH_RENDERER);
				auto* transform = object->GetComponent<ComponentTransform>(TRANSFORM);
				check(mesh && mesh->Resource() && transform, "Grid mesh missing");
				auto pos = transform->position;
				int x = int(pos.x + 9) / 2;
				int z = int(pos.z + 9) / 2;
				check(x >= 0 && x < 10 && z >= 0 && z < 10 && pos.Equals(float3(float(2 * x - 9), 0, float(2 * z - 9))) &&
					object->name == "Box_" + std::to_string(z) + "_" + std::to_string(x), "Grid spacing or name");
				names.insert(object->name);
			}
			check(names.size() == 100, "Grid has overlapping boxes");
		};

		Json expanded = Json::array();
		for (int z = 0; z < 10; ++z)
		{
			for (int x = 0; x < 10; ++x)
			{
				auto name = "Box_" + std::to_string(z) + "_" + std::to_string(x);
				expanded.push_back({{"action", "create_node"}, {"args", {{"name", name}, {"kind", "mesh"}}}});
				expanded.push_back({{"action", "bind_asset"}, {"args", {{"node", name}, {"component", "mesh"}, {"asset", "Packages/Primitives/cube.fbx"}}}});
				expanded.push_back({{"action", "transform"}, {"args", {{"node", name}, {"position", {x * 2 - 9, 0, z * 2 - 9}}}}});
			}
		}
		auto compact = Json::array({{{"action", "procedure"}, {"args", program}}});
		for (bool bulk : {false, true})
		{
			api.snapshot(chat.id);
			const auto& input = bulk ? compact : expanded;
			auto start = Clock::now();
			auto plan = compile(input);
			size_t bytes = 0;
			for (auto& step : plan.steps)
			{
				auto result = execute(step);
				bytes += result.dump().size();
				if (bulk)
				{
					auto bounds = result.at("localPositions");
					check(result.at("created") == 100 && bounds.at("verified") == 100 && bounds.at("distinct") == 100 &&
						bounds.at("min") == Json::array({-9, 0, -9}) && bounds.at("max") == Json::array({9, 0, 9}), "Grid summary");
				}
			}
			auto ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
			printf("Ember grid %s: %zu plan steps, %zu input bytes, %zu result bytes, %.2f ms local with history\n",
				bulk ? "procedure" : "individual", plan.steps.size(), input.dump().size(), bytes, ms);
			check(chat.access.objects.size() == 100, "Grid cleanup ownership");
			if (bulk)
			{
				auto& tree = EditorProperties::Instance()->hierarchy;
				auto* root = app.scene->Authored();
				auto* box = root->children.back();
				auto folder = EditorHierarchy::Folder(box);
				check(!folder.empty() && EditorHierarchy::Folders(root).size() == 2, "Ember did not reuse nested folders");
				auto rows = api.execute({"hierarchy", Json::object(), Access::Hierarchy});
				check(rows.back().at("folder") == Json::array({"Layout", "Boxes"}), "Missing folder in Ember hierarchy");
				Ember::Step sample{"hierarchy", Json::object(), Access::Hierarchy};
				sample.resultBudget = 2048;
				auto firstPage = api.execute(sample);
				check(firstPage.dump().size() <= sample.resultBudget && firstPage.at("nextOffset") == firstPage.at("nodes").size(),
					"Hierarchy was truncated inside a node");
				auto originalName = box->name;
				box->name = std::string(4096, 'x');
				sample.args["search"] = box->name;
				auto oversized = api.execute(sample);
				box->name = originalName;
				check(oversized.dump().size() <= sample.resultBudget && oversized.at("nodes").size() == 1 &&
					oversized.at("nodes").front().at("id") == box->uuid && oversized.at("nodes").front().at("detailsOmitted"),
					"An oversized hierarchy name broke the result budget");
				auto query = Json::parse(R"({"folder":["Layout","Boxes"],"search":"box_9_","component":"mesh","limit":4})");
				auto page = api.execute({"hierarchy", query, Access::Hierarchy});
				check(page.at("nodes").size() == 4 && page.at("nextOffset") == 4, "Hierarchy filters or first page");
				query["offset"] = 8;
				page = api.execute({"hierarchy", query, Access::Hierarchy});
				check(page.at("nodes").size() == 2 && !page.contains("nextOffset"), "Last page of filtered hierarchy");
				query["component"] = "camera";
				query["offset"] = 0;
				check(api.execute({"hierarchy", query, Access::Hierarchy}).at("nodes").empty(), "Hierarchy ignored component");
				auto key = EditorHierarchy::Key(root, folder);
				tree.locked.insert(key);
				bool refused = false;
				try
				{
					api.execute({"rename_node", {{"node", box->uuid}, {"name", "Changed"}}, Access::Hierarchy});
				}
				catch (const EditorIssue&)
				{
					refused = true;
				}
				tree.locked.erase(key);
				check(refused && box->name != "Changed", "Ember bypassed a folder lock");
			}
			verify();
			history.Request(chat.id, false);
			check(Scripts::Snapshot(app.scene->Authored()) == before, "Grid undo");
			history.Request(chat.id, true);
			verify();
			history.Request(chat.id, false);
			history.Forget(chat.id);
			chat.access = {};
			++chat.id;
		}

		auto layers = compile(Json::parse(R"([{"action":"procedure","args":{"steps":[
			{"for":"y","count":10,"steps":[
				{"action":"create_node","args":{"kind":"empty","folder":[],"name":{"concat":["Layer_","$y"]}},"as":"layer"},
				{"for":"i","count":100,"steps":[
					{"action":"create_node","args":{"kind":"mesh","parent":"$layer","name":{"concat":["Cube_","$y","_","$i"]}},"as":"cube"},
					{"action":"bind_asset","args":{"node":"$cube","component":"mesh","asset":"Packages/Primitives/cube.fbx"}},
					{"let":"cell","value":[{"%":["$i",10]},"$y",{"Floor":[{"/":["$i",10]}]}]},
					{"action":"transform","args":{"node":"$cube","position":{"-":[{"*":[2,"$cell"]},[9,9,9]]}}}
				]}
			]}
		]}}])"));
		api.snapshot(chat.id);
		check(execute(layers.steps.front()).at("created") == 1010, "Cylinder setup");
		const auto grid = Scripts::Snapshot(app.scene->Authored());

		chat.turns.emplace_back();
		api.snapshot(chat.id);
		const auto cylinder = Json::parse(R"([{"action":"procedure","args":{"steps":[
			{"for":"y","count":10,"steps":[
				{"let":"height","value":{"-":[{"*":[2,"$y"]},9]}},
				{"for":"i","count":100,"steps":[
					{"let":"angle","value":{"*":[{"Tau":[]},{"/":["$i",100]}]}},
					{"let":"p","value":[{"*":[32,{"Cos":["$angle"]}]},"$height",{"*":[32,{"Sin":["$angle"]}]}]},
					{"action":"transform","args":{"node":{"concat":["Cube_","$y","_","$i"]},"position":"$p"}}
				]}
			]}
		]}}])");
		auto start = Clock::now();
		auto move = compile(cylinder);
		auto result = execute(move.steps.front());
		auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
		const auto& bounds = result.at("localPositions");
		check(result.at("created") == 0 && bounds.at("verified") == 1000 && bounds.at("distinct") == 1000, "Cylinder summary");
		int rings = 0;
		for (auto* layer : app.scene->Authored()->children)
		{
			if (!layer->name.starts_with("Layer_")) continue;
			check(layer->children.size() == 100, "Cylinder ring size");
			int y = std::stoi(layer->name.substr(6));
			for (auto* cube : layer->children)
			{
				auto* transform = cube->GetComponent<ComponentTransform>(TRANSFORM);
				check(transform && cube->name.starts_with("Cube_" + std::to_string(y) + "_"), "Cylinder parent");
				auto pos = transform->position;
				check(pos.y == float(y * 2 - 9), "Cylinder layer height");
				pos.y = 0;
				check(math::Abs(pos.Length() - 32.f) < 0.0001f, "Cylinder radius");
				int index = std::stoi(cube->name.substr(cube->name.rfind('_') + 1));
				const float angle = math::DegToRad(3.6f * index);
				const float3 expected(32.f * math::Cos(angle), 0.f, 32.f * math::Sin(angle));
				check(pos.Distance(expected) < 0.0001f, "Cylinder angular spacing");
			}
			++rings;
		}
		check(rings == 10, "Cylinder layer count");
		printf("Ember hollow cylinder: 1000 moves, %zu input bytes, %zu result bytes, %.2f ms local with history\n",
			cylinder.dump().size(), result.dump().size(), elapsed);
		history.Request(chat.id, false);
		check(Scripts::Snapshot(app.scene->Authored()) == grid, "Cylinder undo");
		history.Request(chat.id, false);
		check(Scripts::Snapshot(app.scene->Authored()) == before, "Cylinder setup undo");
		history.Forget(chat.id);
		chat.access = {};
		++chat.id;

		auto mixed = Json::parse(R"([{"action":"procedure","args":{"steps":[
			{"action":"create_node","args":{"name":"Group"},"as":"group"},
			{"action":"create_node","args":{"name":"Seed","kind":"light"},"as":"a"},
			{"action":"duplicate_node","args":{"node":"$a"},"as":"b"},
			{"action":"rename_node","args":{"node":"$b","name":"Copy"}},
			{"action":"reparent_node","args":{"node":"$b","parent":"$group"}},
			{"action":"light","args":{"node":"$b","intensity":0.8}},
			{"action":"set_active","args":{"node":"$a","active":false}},
			{"action":"create_node","args":{"name":"TestCamera","kind":"camera"},"as":"camera"},
			{"action":"transform","args":{"node":"$camera","position":[1,2,3]}},
			{"action":"transform","args":{"node":"$a","position":[1,2,3]}},
			{"action":"camera","args":{"node":"$camera","near":0.5,"far":100,"fov":60}}
		]}}])");
		auto batch = compile(mixed);
		api.snapshot(chat.id);
		auto summary = execute(batch.steps.front());
		check(summary.at("created") == 4 && summary.contains("warning"), "Missing sibling overlap warning");
		auto* root = app.scene->Authored();
		auto found = std::ranges::find(root->children, "Seed", &GameObject::name);
		check(found != root->children.end() && !(*found)->active, "Procedure reference");
		auto* seed = *found;
		api.snapshot(chat.id);
		seed->active = true;
		auto conflict = compile(Json::parse(R"([{"action":"procedure","args":{"steps":[
			{"action":"rename_node","args":{"node":"Seed","name":"Overwritten"}}
		]}}])"));
		bool preserved = false;
		try
		{
			execute(conflict.steps.front());
		}
		catch (const EditorIssue& issue)
		{
			preserved = std::string_view(issue.what()).contains("changed while planning");
		}
		check(preserved && seed->active && seed->name == "Seed", "Procedure overwrote a manual change");
		history.Request(0, false);
		history.Request(chat.id, false);
		check(Scripts::Snapshot(app.scene->Authored()) == before, "Mixed undo");
		history.Forget(chat.id);
		++chat.id;

		auto failing = Json::parse(R"([{"action":"procedure","args":{"steps":[
			{"action":"create_node","args":{"name":"Temporary","kind":"empty"},"as":"temp"},
			{"action":"transform","args":{"node":"$temp","position":[1,2,3]}}
		]}}])");
		auto plan = compile(failing);
		bool failed = false;
		try
		{
			execute(plan.steps.front());
		}
		catch (const EditorIssue& issue)
		{
			const std::string_view error = issue.what();
			failed = error.contains("rolled back") && error.contains("kind spatial");
		}
		check(failed && Scripts::Snapshot(app.scene->Authored()) == before, "Grid rollback");
		puts("PASS Ember procedural grid, ownership, undo, redo and rollback");
	}
}

// --ember-test runs in a newly created disposable project with no provider requests.
void EmberTeamUITest(ModuleAI& ai);
void EmberTeamTest(Application& app, const Ember::Executor& editor);

void EmberEditorTest(Application& app, int frame)
{
	using J = Ember::Json;
	auto& editor = *app.editor;
	auto& commands = editor.ember->chatSession.editor;
	auto check = [](bool valid, const char* message)
	{
		if (!valid) throw std::runtime_error(message);
	};
	if (frame == 0)
	{
		EmberTeamUITest(*editor.ai);
		EmberTeamTest(app, commands);
		return;
	}
	if (frame != 3)
	{
		auto& chatSession = editor.ember->chatSession;
		static ImGuiID overlay = 0;
		static std::map<ImGuiID, ImGuiID> selectedTabs;
		static ImGuiID initialFocus = 0;
		static int openedMarkdown = 0;
		static GameObject* original = nullptr;
		static GameObject* other = nullptr;
		const std::string first = "Assets/Scenes/EmberA.sc";
		if (frame == 136)
		{
			auto& chat = chatSession.Current();
			check(app.scene->Authored() == other && !Scripts::Snapshot(other).dump().contains("Only in A"),
				"Background edit affected the new scene");
			check(chat.Waiting() && chat.turns.back().plan.steps.back().action == "save_scene",
				"Detached scene did not wait for save approval");
			editor.history->Switch(first);
			check(app.scene->Authored() == original && chatSession.workingScene.empty() &&
					Scripts::Snapshot(original).dump().contains("Only in A"), "Scene did not reattach with live changes");
			chatSession.Approve(true);
			return;
		}
		if (frame == 144)
		{
			auto& chat = chatSession.Current();
			check(!chat.Busy() && chat.turns.back().error.empty() && GameFiles::Read(first).contains("Only in A"),
				"Background task failed after the user returned");
			check(editor.ai->SetApprovals({}).empty(), "Failed to reset save approvals");
			auto& pending = chat.turns.emplace_back();
			pending.messages.user = "Place another object";
			pending.scenePath = first;
			pending.plan.required = Ember::Access::Hierarchy;
			pending.plan.steps.push_back({"create_node", {{"name", "Save in background"}}, Ember::Access::Hierarchy});
			editor.history->Switch("");
			other = app.scene->Authored();
			chat.draft = "Take a screenshot of this scene";
			check(chatSession.Send() && chat.queuedMessage == "Take a screenshot of this scene" && chat.queuedScene.empty(),
				"New scene request did not wait for the previous scene");
			return;
		}
		if (frame == 164)
		{
			auto& chat = chatSession.Current();
			check(!chat.Busy() && chatSession.workingScene.empty() && chat.queuedMessage.empty() &&
					chat.turns.back().localCapture && !chat.turns.back().generated.empty(), "Queued command did not complete");
			check(app.scene->Authored() == other && GameFiles::Read(first).contains("Save in background") &&
					!Scripts::Snapshot(other).dump().contains("Save in background"), "Background save changed the active scene");
			puts("Verified archive completeness, scene continuity, save approvals and queued work");
			return;
		}
		if (frame == 6)
		{
			ImGui::GetIO().AddKeyEvent(ImGuiKey_F1, false);
			pugi::xml_document settings;
			auto saved = settings.append_child("Docs");
			editor.docs->Save(saved);
			check(std::string_view(saved.attribute("page").as_string()) == "Editor/Inspector.md",
				"F1 did not open Inspector help");
			saved.attribute("scroll") = 135.f;
			editor.docs->Load(saved);
			auto restored = settings.append_child("Restored");
			editor.docs->Save(restored);
			check(restored.attribute("scroll").as_float() == 135.f &&
					std::string_view(restored.child("Open").attribute("folder").as_string()) == "Editor",
				"Docs reading position or categories were lost");
			editor.docs->quote("Inspector selection");
			check(chatSession.Current().draft.contains("Inspector selection") && !chatSession.Current().job,
				"Ask Ember failed to prepare a draft");
			editor.docs->quote("More details");
			check(chatSession.Current().draft.contains("Inspector selection") &&
					chatSession.Current().draft.contains("More details") && !chatSession.Current().job,
				"Add to Chat replaced or sent the draft");
			auto* docs = ImGui::FindWindowByName("Docs");
			auto* scene = ImGui::FindWindowByName("Scene");
			check(docs && scene && docs->DockId && docs->DockId == scene->DockId && docs->Active,
				"Docs did not open alongside Scene");
			editor.docs->enabled = false;
			ImGui::SetWindowFocus("Scene");
			puts("Docs window, API search, section links and Ember context passed");
			if (auto* focused = ImGui::GetCurrentContext()->NavWindow) initialFocus = focused->RootWindow->ID;
			for (auto panel : Ember::panels)
			{
				auto* w = ImGui::FindWindowByName(panel.title);
				if (w && w->Active && w->DockNode && w->DockNode->VisibleWindow == w)
				{
					selectedTabs[w->DockNode->ID] = w->ID;
				}
			}
			ImGuiContextHook hook{};
			hook.Type = ImGuiContextHookType_EndFramePre;
			hook.UserData = &editor;
			hook.Callback = [](ImGuiContext* context, ImGuiContextHook* hook)
			{
				auto* editor = static_cast<ModuleEditor*>(hook->UserData);
				if (editor->PanelByTitle("Hierarchy")->enabled || editor->PanelByTitle("Code Editor")->enabled)
				{
					throw std::runtime_error("Capture temporarily revealed a hidden window.");
				}
				if (initialFocus && context->NavWindow && context->NavWindow->RootWindow->ID != initialFocus)
				{
					throw std::runtime_error(std::string("Capture temporarily moved keyboard focus to ") +
						context->NavWindow->RootWindow->Name + " at frame " + std::to_string(context->FrameCount));
				}
				auto* vp = ImGui::GetMainViewport();
				ImGui::GetForegroundDrawList(vp)->AddRectFilled(vp->Pos, {vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y},
					IM_COL32(251, 3, 179, 255));
			};
			overlay = ImGui::AddContextHook(ImGui::GetCurrentContext(), &hook);
			Ember::Profile profile;
			profile.name = "Offline capture";
			profile.provider = Ember::Provider::LMStudio;
			profile.endpoint = Ember::DefaultEndpoint(profile.provider);
			profile.model = "text-only";
			check(editor.ai->Save(profile, {}, false, true).empty() && editor.ai->Enable(true).empty(), "Offline setup failed");
			chatSession.Sync();
			editor.ember->browser.visible = false;
			chatSession.Current().draft = "Take screenshots of the Scene, Hierarchy, Code Editor, Inspector, Game, Console, Library, Configuration, Project Settings, About and Ember windows";
			check(chatSession.Send() && !chatSession.Current().job && chatSession.Current().turns.back().plan.blocked, "Screenshot preflight missing");
			chatSession.Grant(false);
			check(!app.scene->Locked(), "Ember unexpectedly blocked scene switching");
			return;
		}
		auto& chat = chatSession.Current();
		auto& turn = chat.turns.back();
		if (frame == 102)
		{
			ImGui::RemoveContextHook(ImGui::GetCurrentContext(), overlay);
			check(!chat.Busy() && turn.error.empty() && turn.generated.size() == 1, "Private Game inspection did not finish");
			const auto& file = chatSession.vault.ById(turn.generated.front());
			check((file.sourceWindows & Ember::Access::Code) && turn.plan.steps.front().result.contains("Private Game"),
				"Game verification accidentally captured the user's Play session");
			auto pic = Ember::LoadPicture(chatSession.vault.Path(file));
			auto center = (size_t(pic.height / 2) * pic.width + pic.width / 2) * 4;
			check(pic.rgba.at(center) != 255 || pic.rgba.at(center + 1) != 0 || pic.rgba.at(center + 2) != 255,
				"The live Game overlay leaked into the private preview");
			check(app.scene->Playing(), "Private inspection stopped the user's Play session");
			puts("Verified private Game rendering while the live Game is visible");
			commands.execute({"stop", J::object()});
			chat.draft = "Take a screenshot of Ember";
			check(chatSession.Send() && chat.turns.back().plan.blocked == Ember::Access::Chat, "Expected Ember permission");
			chatSession.Grant(false);
			return;
		}
		if (frame == 110)
		{
			openedMarkdown = ImGui::GetFrameCount();
			EditorProperties::Instance()->codeEditor->OpenDocument("Assets/Tests/Plan.MD");
			check(!chat.Busy() && turn.error.contains("restricted panel") && turn.generated.empty(),
				"Ember capture leaked a previously authorized panel");
			printf("Verified revoked permissions inside Ember\n");
			chat.draft = "Takea  screenshot of the game scene";
			check(chatSession.Send() && !chat.job, "Edit mode screenshot used a provider");
			return;
		}
		if (!turn.error.empty()) throw std::runtime_error(turn.error);
		check(!chat.Busy() && !chat.job && turn.localCapture, "Local screenshot did not finish");
		if (frame == 94 || frame == 124)
		{
			auto& args = turn.plan.steps.front().args;
			check(turn.generated.size() == 1 && args.at("window") == (frame == 94 ? "Game" : "Scene") &&
					args.at("mode") == "viewport",
				"Wrong game scene viewport");
			if (frame == 124)
			{
				auto rendered = [&](const char* child)
				{
					for (auto* panel : ImGui::GetCurrentContext()->Windows)
					{
						if (strstr(panel->Name, child) && panel->LastFrameActive > openedMarkdown &&
							panel->ContentSize.y > 0) return true;
					}
					return false;
				};
				check(rendered("##MarkdownSource") && rendered("##MarkdownPreview"),
					"Markdown split preview did not render");
				EditorProperties::Instance()->codeEditor->OpenDocument("Assets/Tests/Notes.TXT");
				chat.draft = "show me the screenshot";
				check(chatSession.Send() && !chat.job, "Screenshot replay used a provider");
			}
			else
			{
				auto& file = chatSession.vault.ById(turn.generated.front());
				check(file.sourceWindows == Ember::Access::Game && turn.plan.steps.front().result.contains("Live Game"),
					"Visible Game was replaced by the background preview");
				auto pic = Ember::LoadPicture(chatSession.vault.Path(file));
				auto center = (size_t(pic.height / 2) * pic.width + pic.width / 2) * 4;
				check(pic.rgba.at(center) == 255 && pic.rgba.at(center + 1) == 0 && pic.rgba.at(center + 2) == 255,
					"Game viewport lost its overlay");
				Ember::Step isolated{"play", {{"frames", 2}}};
				J background;
				while (!commands.background(chat.id, isolated, background))
				{
					SDL_Delay(5);
				}
				chat.draft = "Take a clean screenshot of Game";
				check(chatSession.Send() && !chat.job, "Private capture used a provider");
				chat.turns.back().plan.steps.front().args["view"] = "private";
			}
			return;
		}
		if (frame == 128)
		{
			bool plainEditor = false;
			for (auto* panel : ImGui::GetCurrentContext()->Windows)
			{
				if (!panel->Active) continue;
				if (strstr(panel->Name, "Code Editor/TextEditor_")) plainEditor = true;
				check(!strstr(panel->Name, "##MarkdownPreview"), "TXT showed a Markdown preview");
			}
			check(plainEditor, "TXT did not open a single text editor");
			check(turn.generated == chat.turns.at(chat.turns.size() - 2).generated &&
					turn.plan.steps.front().action == "show_screenshot",
				"Screenshot replay did not use the original file");
			printf("Verified game scene routing during Play and editing, and local screenshot replay\n");
			const auto referenced = turn.generated.front();
			const auto file = chatSession.vault.Path(chatSession.vault.ById(referenced));
			const auto count = chat.turns.size();
			chat.draft = "Keep this draft";
			check(chatSession.ArchiveConversation(), "Could not archive the conversation");
			const auto archives = chatSession.vault.Archives();
			check(archives.size() == 1 && chat.turns.empty() && chat.draft.empty(), "Archive did not reset the conversation");
			const auto archive = chatSession.vault.ReadArchive(archives.front());
			check(archive.at("turns").size() == count && archive.at("draft") == "Keep this draft" &&
					archive.at("files").contains(referenced) && std::filesystem::exists(file), "Archive lost history or removed a file");

			check(app.scene->SaveScene(first), "Could not prepare the first scene");
			Ember::Approvals ask;
			ask.overrides["save_scene"] = {Ember::Policy::Ask, true};
			check(editor.ai->SetApprovals(ask).empty(), "Could not require save approval");
			original = app.scene->Authored();
			auto& pending = chat.turns.emplace_back();
			pending.messages.user = "Place an object";
			pending.scenePath = first;
			pending.plan.required = Ember::Access::Hierarchy;
			pending.plan.steps.push_back({"create_node", {{"name", "Only in A"}}, Ember::Access::Hierarchy});
			check(!chatSession.ArchiveConversation(), "Archived a busy conversation");
			editor.history->Switch("");
			other = app.scene->Authored();
			check(other != original && chatSession.workingScene == first, "A scene switch replaced Ember's work");
			return;
		}
		check(turn.generated.size() == (frame == 68 ? 11 : 2), "Incomplete screenshot batch");
		for (auto& id : turn.generated)
		{
			auto& file = chatSession.vault.ById(id);
			auto pic = Ember::LoadPicture(chatSession.vault.Path(file));
			check(file.sourceWindows && pic.width > 10 && pic.height > 10, "Invalid screenshot dimensions or access");
			if (frame == 68)
			{
				auto offset = (size_t(pic.height / 2) * pic.width + pic.width / 2) * 4;
				check(pic.rgba[offset] != 251 || pic.rgba[offset + 1] != 3 || pic.rgba[offset + 2] != 179,
					"Unrelated foreground overlay appeared in capture");
				bool detail = false;
				for (size_t i = 4; i < pic.rgba.size(); ++i)
				{
					if (pic.rgba[i] != pic.rgba[i % 4])
					{
						detail = true;
						break;
					}
				}
				check(detail, "Blank window screenshot");
			}
			printf("Verified %s %dx%d\n", file.name.c_str(), pic.width, pic.height);
		}
		check(!editor.PanelByTitle("Hierarchy")->enabled && !editor.PanelByTitle("Code Editor")->enabled,
			"Capture left hidden panels open");
		if (frame == 68)
		{
			check(!app.scene->Locked(), "Scene switching stayed locked after completion");
			check(!editor.ember->notice.empty(), "Missing quiet completion notice for an unfocused Ember window");
			ImGui::RemoveContextHook(ImGui::GetCurrentContext(), overlay);
			for (auto [node, tab] : selectedTabs)
			{
				auto* dock = ImGui::DockContextFindNodeByID(ImGui::GetCurrentContext(), node);
				check(dock && dock->VisibleWindow && dock->VisibleWindow->ID == tab, "Capture changed dock tab selection");
			}
			auto* focused = ImGui::GetCurrentContext()->NavWindow;
			check(!initialFocus || (focused && focused->RootWindow->ID == initialFocus), "Capture changed window focus");
			printf("Verified %zu dock selections and editor focus\n", selectedTabs.size());
			commands.execute({"play", J::object()});
			Ember::Step isolated{"play", {{"frames", 2}}};
			J background;
			while (!commands.background(chat.id, isolated, background))
			{
				SDL_Delay(5);
			}
			auto* simulation = commands.simulation(chat.id);
			check(simulation, "Missing isolated Play");
			const auto& preview = simulation->view;
			check(preview.contains("camera"), "Missing simulation camera");
			check(preview.contains("drawings") && Ember::Unbase64(preview.at("drawings").get<std::string>()).contains("Private HUD"),
				"Missing private Game drawings");
			editor.PanelByTitle("Game")->enabled = false;
			chat.draft = "Take clean screenshots of the Scene and Game viewports";
			check(chatSession.Send() && !chat.job, "Viewport capture used the provider");
		}
		else
		{
			auto state = commands.execute({"game_state", J::object()});
			check(chatSession.vault.ById(turn.generated.back()).sourceWindows & Ember::Access::Code,
				"The background Game screenshot did not retain the simulation permissions");
			check(state.at("playing") && !state.at("paused") && state.at("frame") > 0, "Capture interrupted gameplay");
			check(turn.plan.steps.back().result.contains("Hidden Game"), "Missing hidden Game preview warning");
			auto* game = static_cast<WindowGame*>(editor.PanelByTitle("Game"));
			game->enabled = true;
			ImGui::SetWindowFocus("Game");
			// Draw a marker in the same list as game gizmos while isolated Play is still active.
			ImGuiContextHook marker{};
			marker.Type = ImGuiContextHookType_EndFramePre;
			marker.UserData = game;
			marker.Callback = [](ImGuiContext*, ImGuiContextHook* hook)
			{
				auto* w = ImGui::FindWindowByName("Game");
				if (!w || !w->Active || w->Hidden) return;
				auto area = static_cast<WindowGame*>(hook->UserData)->VisibleViewport();
				auto p = area.GetCenter();
				w->DrawList->PushClipRect(area.Min, area.Max);
				w->DrawList->AddRectFilled({p.x - 8, p.y - 8}, {p.x + 8, p.y + 8}, IM_COL32(255, 0, 255, 255));
				w->DrawList->PopClipRect();
			};
			overlay = ImGui::AddContextHook(ImGui::GetCurrentContext(), &marker);
			printf("Verified capture during Play\n");
			chat.draft = "Takea  screenshot of the game scene";
			check(chatSession.Send() && !chat.job, "Play screenshot used a provider");
		}
		return;
	}
	EmberTeamUITest(*editor.ai);
	check(ImGui::GetLabelIcon("Hierarchy.folder") != ImTextureID_Invalid &&
		ImGui::GetLabelIcon("Hierarchy.lock") != ImTextureID_Invalid, "Missing Hierarchy icons");
	check(ImGui::GetLabelIcon("Ember.Activity") != ImTextureID_Invalid,
		"Ember activity sprite did not load");
	check(ImGui::GetLabelIcon("Ember.Information") != ImTextureID_Invalid,
		"Ember information icon did not load");
	check(ImGui::GetLabelIcon("Icon.Engine") != ImTextureID_Invalid,
		"Engine icon did not load");
	{
		auto* console = static_cast<WindowConsole*>(editor.PanelByTitle("Console"));
		pugi::xml_document project;
		auto settings = project.append_child("Console");
		console->LoadFilters(settings);
		console->SaveFilters(settings);
		check(!settings.attribute("showEmber").as_bool(true) && !settings.attribute("showEngine").as_bool(true),
			"Ember and engine messages must start hidden");
		settings.attribute("showEngine") = true;
		console->LoadFilters(settings);
		console->SaveFilters(settings);
		check(!settings.attribute("showEmber").as_bool(true) && settings.attribute("showEngine").as_bool(false),
			"Console sources were not kept with the project");
		Loggs messages;
		messages.AddLog("Door missing", LOG_TYPE::ATTENTION, "1", LOG_SOURCE::GAME);
		messages.AddLog("Door missing", LOG_TYPE::ERRO, "2", LOG_SOURCE::GAME);
		messages.AddLog("Door missing", LOG_TYPE::ERRO, "3", LOG_SOURCE::GAME);
		messages.AddLog("Door missing", LOG_TYPE::ERRO, "4", LOG_SOURCE::ENGINE);
		check(messages.Size() == 4 && messages.Size(true) == 3 &&
			messages.GetType(0, true) == LOG_TYPE::ATTENTION && messages.GetCollapseCount(0) == 1 &&
			messages.GetType(1, true) == LOG_TYPE::ERRO && messages.GetCollapseCount(1) == 2 &&
			std::string_view(messages.GetTime(1, true)) == "3" && messages.GetSource(2, true) == LOG_SOURCE::ENGINE,
			"Collapsed Console messages lost severity, source, count or latest time");
	}
	{
		using Ember::Policy;
		for (auto prompt : {"Take assets from the Vault", "Please get the player animations from my shared vault.",
			"Use Vault assets for the level.", "Use the Vault for character models.", "Please use the Vault.",
			"Make a game using textures in the Vault.", "Can you pull models from VAULT?"})
		{
			check(Ember::VaultAssetRequest(prompt) == true, "Explicit Vault request was missed");
		}
		for (auto prompt : {"How do I take assets from the Vault?", "Don't get assets from the vault.", "Use the vault door.",
			"Get models. What's in the Vault?", "Use Vault assets. Do not send anything.", "Explain \"use Vault assets\".",
			"Can Ember take assets from the Vault?", "Use Vault assets offline.", "Pick a character from a vault.",
			"Let players use the vault for gold.", "Enemies can take the vault.", "Display 'get assets from the Vault'."})
		{
			check(!Ember::VaultAssetRequest(prompt).value_or(false), "Unrequested Vault access");
		}
		check(!Ember::VaultAssetRequest("Change the floor color.").has_value(), "Unrelated steering changed Vault access");
		check(Ember::VaultAssetRequest("Don't send anything else.") == false, "Sharing restriction left Vault access enabled");
		Ember::Approvals approvals;
		for (const auto& rule : Ember::approvalRules)
		{
			const bool content = std::string_view(rule.key) == "vault_inspect";
			check(approvals.GetPolicy(rule.key) == (content ? Policy::Ask : Policy::Automatic), "Unexpected default policy");
			for (Policy policy : {Policy::Automatic, Policy::Task, Policy::Ask, Policy::Deny})
			{
				approvals.global = policy;
				const auto inherited = content && policy == Policy::Automatic ? Policy::Ask : policy;
				check(approvals.GetPolicy(rule.key) == inherited, "Global approval was ignored");
				check(approvals.GetPolicy(rule.key, true) == policy, "A Vault request overrode Global");
				approvals.overrides[rule.key] = {Policy::Automatic, true};
				check(approvals.GetPolicy(rule.key) == Policy::Automatic, "Automatic override was ignored");
				approvals.overrides.at(rule.key).enabled = false;
				check(approvals.GetPolicy(rule.key) == inherited, "Disabled override did not inherit Global");
			}
			approvals.global = Policy::Automatic;
		}
		for (Policy policy : {Policy::Automatic, Policy::Task, Policy::Ask, Policy::Deny})
		{
			approvals.overrides["vault_inspect"] = {policy, true};
			check(approvals.GetPolicy("vault_inspect", true) == policy, "A Vault request ignored an explicit override");
		}
		approvals.overrides.erase("vault_inspect");
		approvals.global = Policy::Task;
		approvals.overrides["compile"] = {Policy::Deny, true};
		approvals.overrides["build"] = {Policy::Ask, false};
		check(editor.ai->SetApprovals(approvals).empty(), "Failed to save approvals");
		ModuleAI restored(&app, std::filesystem::current_path() / "TestPreferences");
		restored.Init();
		const auto& loaded = restored.GetApprovals();
		check(loaded.GetPolicy("compile") == Policy::Deny && loaded.GetPolicy("build") == Policy::Task &&
			loaded.overrides.at("build").policy == Policy::Ask, "Approval overrides did not survive reload");
		check(editor.ai->SetApprovals({}).empty() && editor.ai->GetApprovals().overrides.empty() &&
			editor.ai->GetApprovals().global == Policy::Automatic, "Failed to reset approvals");
		printf("Ember approval defaults, overrides, persistence and reset passed\n");
	}
	TestChatGPTProtocol();
	TestClaudeCode(app);
	TestEmberRecovery();
	TestEmberDiscovery();
	TestEmberPlanCorrections();
	TestEmberProcedure(app, commands);
	auto command = [&](std::string action, J args)
	{
		Ember::Plan plan;
		plan.autoTesting = true;
		if (action == "window")
		{
			const std::string verb = args.at("open").get<bool>() ? "Open " : "Close ";
			check(Ember::WindowPrompt(verb + args.at("window").get<std::string>(), plan), "Missing local command");
			return plan.steps.front();
		}
		J step = {{"action", action}, {"args", args}};
		Ember::AppendPlan(plan, {{"id", "engine_plan", {{"steps", J::array({step})}, {"windows", J::array()}, {"follow_up", false}}}});
		return plan.steps.front();
	};
	auto run = [&](std::string action, J args)
	{
		auto step = command(action, args);
		check(step.approval.empty() && commands.review(step).empty(), ("Unexpected approval requirement for " + action).c_str());
		return commands.execute(step);
	};
	for (auto panel : Ember::panels)
	{
		auto* window = editor.PanelByTitle(panel.title);
		check(window, "Unknown window in permission settings");
		const auto initial = window->enabled;
		for (bool open : {!initial, initial})
		{
			auto step = command("window", {{"window", panel.title}, {"open", open}});
			check(step.needs == panel.bit, "Wrong permission for window");
			commands.execute(step);
			check(window->enabled == open, "Window visibility did not change");
		}
	}
	run("window", {{"window", "Code Editor"}, {"open", false}});
	run("window", {{"window", "Hierarchy"}, {"open", false}});
	J probe;
	if (std::filesystem::is_regular_file("cube.fbx"))
	{
		auto model = command("import_asset", {{"source", Projects::Utf8(std::filesystem::absolute("cube.fbx"))}, {"path", "Assets/Probe.fbx"}});
		check(!model.approval.empty(), "Missing import confirmation");
		model.state = Ember::Step::Approved;
		J imported;
		while (!commands.background(90, model, imported))
		{
			SDL_Delay(1);
		}
		check(imported == "Assets/Probe.fbx", "Background import failed");
		app.resources->PreUpdate();
		probe = run("place_model", {{"path", "Assets/Probe.fbx"}, {"name", "Ember probe"}});
		printf("Imported and placed the FBX fixture\n");
	}
	else probe = run("create_node", {{"name", "Ember probe"}});
	auto id = probe.at("id");
	auto character = command("place_ember", J::object());
	check(!character.approval.empty(), "Installing a built-in controller needs approval");
	run("add_component", {{"node", id}, {"component", "Director"}});
	auto timeline = run("animation", {{"node", id}, {"component", "Director"}, {"properties", {{"length", 7}}}});
	check(timeline.at("properties").at("length") == 7, "Timeline authoring failed");
	check(run("animation", {{"node", id}, {"component", "Director"}}) == timeline, "Timeline inspection failed");
	auto removeDirector = command("remove_component", {{"node", id}, {"component", "Director"}});
	removeDirector.state = Ember::Step::Approved;
	commands.execute(removeDirector);
	puts("Animation authoring, inspection and Ember placement approval passed");
	run("transform", {{"node", id}, {"rotation", {0, 45, 0}}});
	check(run("inspect", {{"node", id}}).at("Name") == "Ember probe", "Missing scene edit");
	auto* userSelection = SceneProperties::Instance()->GetSelectedGO();
	const auto position = CameraProperties::Instance()->editorCamera.frustum.pos;
	run("select_node", {{"node", id}});
	const auto mode = CameraProperties::Instance()->editorCamera.drawMode;
	auto view = run("scene_camera", {{"position", {7, 12, 16}}, {"target", {0, 0, 0}}, {"drawMode", "Wireframe"}});
	check(view.at("drawMode") == "Wireframe" && CameraProperties::Instance()->editorCamera.drawMode == mode,
		"Ember draw mode leaked to the editor");
	run("scene_camera", {{"drawMode", "Shaded"}});
	check(userSelection == SceneProperties::Instance()->GetSelectedGO() &&
			CameraProperties::Instance()->editorCamera.frustum.pos.Equals(position),
		"Ember changed selection or camera");
	for (const std::string type : {"Input", "Physics", "MeshRenderer", "Light", "Gizmos", "AudioSource", "Music", "AudioMixer"})
	{
		const auto result = run("code_api", {{"search", type}});
		check(result.size() == 1 && result.front().at("type") == "Lightsteam." + type &&
			!result.front().at("members").empty() && result.dump().size() < 8192, "Incorrect C# type lookup");
	}
	const auto method = run("code_api", {{"search", "Input.GetKey"}});
	check(method.size() == 1 && method.front().at("members").size() == 1 &&
		method.front().at("members").front() == "Boolean GetKey(Lightsteam.Key)", "Incorrect C# method lookup");
	run("create_folder", {{"path", "Assets/Tests"}});
	auto file = "Assets/Tests/Probe.cs";
	run("create_script", {{"path", file}});
	{
		auto& scripts = Authoring::GetProject();
		auto* console = static_cast<WindowConsole*>(editor.PanelByTitle("Console"));
		const auto& buffer = scripts.Buffers().at(file);
		const auto original = buffer.text;
		const bool enabled = console->enabled;
		const bool engine = console->showEngine;
		console->enabled = false;
		console->showEngine = false;
		console->logError = false;
		check(scripts.Edit(file, buffer.revision, "#warning test\nclass Broken { int count = false; }").ok, "Cannot prepare blocked Play");
		editor.StartPlay();
		check(!app.scene->Playing() && console->enabled && !console->showEngine && !console->logError &&
			console->playIssue.path == file && console->playIssue.message.contains(file) &&
			console->playIssue.message.contains("Save") && buffer.Dirty() && GameFiles::Read(file) == original,
			"Blocked Play failed to show the unsaved script in Console or changed the project");
		check(scripts.Save(file, buffer.revision, false).ok, "Cannot prepare a compiler error");
		editor.StartPlay();
		check(!app.scene->Playing() && console->playIssue.path == file && console->playIssue.line == 2 &&
			console->playIssue.column > 0 && console->playIssue.message.contains(file) && console->playIssue.message.contains("CS0029"),
			"Blocked Play missed the C# error after a warning");
		check(scripts.Edit(file, buffer.revision, original).ok && scripts.Save(file, buffer.revision, false).ok,
			"Cannot restore the test script");
		editor.StartPlay();
		check(app.scene->Playing() && console->playIssue.message.empty(), "Successful Play left the previous error in Console");
		check(ScriptUI::SetControl(Authoring::Control::Stop), "Cannot stop the Play test");
		console->enabled = enabled;
		console->showEngine = engine;
		console->logError = true;
		puts("PASS Console shows blocked Play, reports compiler locations and preserves filters and unsaved scripts");
	}
	auto doc = run("read_code", {{"path", file}});
	run("edit_code", {{"path", file}, {"revision", doc.at("revision")}, {"text", "using Lightsteam; public class Probe : Behaviour { "
																				 "public override void OnDrawGameGizmos() { Gizmos.DrawText(new Vector2(8,8), \"Private HUD\"); } "
																				 "public override void Update() { transform.Rotate(Vector3.Up * 5); } }"}});
	auto save = command("save_code", {{"path", file}});
	check(!commands.review(save).empty(), "Missing script save confirmation");
	commands.execute(save);
	auto& project = Authoring::GetProject();
	check(!project.Busy(), "Ember save triggered live compilation");
	Authoring::Project reopened;
	check(reopened.Refresh().ok && reopened.awaitingPublication, "Lost pending Ember script state on reopen");
	check(project.Compile(false).ok && !project.awaitingPublication, "Manual compilation failed");
	run("attach_script", {{"node", id}, {"type", "Probe"}});
	auto deletion = command("delete_asset", {{"path", file}});
	deletion.actor = 91;
	check(commands.review(deletion).contains("Ember probe / Script"), "Script deletion omitted affected object");
	bool refused = false;
	try
	{
		commands.execute(deletion);
	}
	catch (const std::exception&)
	{
		refused = true;
	}
	check(refused && std::filesystem::exists(file), "Unapproved deletion changed disk");
	commands.execute(command("play", J::object()));
	run("pause", J::object());
	commands.execute(command("tick", J::object()));
	auto* instance = Scripts::Find(SceneProperties::Instance()->root, id);
	auto* transform = instance ? instance->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
	check(transform && transform->rotation.y > 49.f, "Script did not rotate the test object");
	auto simulate = [&](std::string action, Ember::Json args)
	{
		auto step = command(action, args);
		step.actor = 91;
		step.state = Ember::Step::Approved;
		J result;
		auto until = SDL_GetTicks() + 70000;
		while (!commands.prepare(91, step) || !commands.background(91, step, result))
		{
			if (SDL_GetTicks() > until) throw std::runtime_error("Worker check timeout.");
			SDL_Delay(10);
		}
		return result;
	};
	check(!editor.ai->AutomaticCompilation(), "Expected optional background compilation");
	auto saved = GameFiles::Read(file);
	auto pending = command("save_code", {{"path", file}});
	check(commands.prepare(91, pending), "Unexpected script wait");
	check(project.Edit(file, project.Buffers().at(file).revision,
					 "using Lightsteam; public class Probe : Behaviour { public override void Update() { "
					 "if (GameTime.FrameCount == 1) WorldTime.Scale = 2; "
					 "if (GameTime.FrameCount == 2) WorldTime.Pause(); "
					 "if (GameTime.FrameCount == 5) WorldTime.Resume(); "
					 "if(Input.GetKeyDown(Key.W) && Input.GetMouseButtonDown(MouseButton.Left)) "
					 "{ Debug.Log(\"Private input\"); transform.Translate(Vector3.Right * 2); } "
					 "if(Input.GetKeyDown(Key.A)) { Debug.Error(\"Probe error\"); for(int i = 0; i < 256; ++i) Debug.Log(i); } } }")
			  .ok,
		"Could not prepare unsaved script");
	bool stale = false;
	try
	{
		commands.prepare(91, pending);
	}
	catch (const std::runtime_error&)
	{
		stale = true;
	}
	check(stale, "Stale save approval was accepted");
	const auto movement = J::array({
		{{"node", id}, {"property", "exists"}, {"expected", true}},
		{{"node", id}, {"property", "active"}, {"expected", true}},
		{{"node", id}, {"property", "dx"}, {"min", 1.99}, {"max", 2.01}},
		{{"node", id}, {"property", "distance"}, {"min", 1.99}}});
	auto checkPlay = simulate("play", {{"frames", 3}, {"input", {{"key", {{"26", 1}}}, {"mouse", {{"1", 1}}}}}, {"checks", movement}});
	check(checkPlay.at("frame") == 3 && checkPlay.at("isolated") && checkPlay.at("messages").size() == 1 &&
			checkPlay.at("messages").dump().contains("Private input") && saved == GameFiles::Read(file),
		"Isolated input or buffer simulation failed");
	check(checkPlay.at("worldPaused") && checkPlay.at("worldScale") == 0 &&
			std::abs(checkPlay.at("worldTime").get<double>() - 3.0 / 60) < 1e-8 &&
			std::abs(checkPlay.at("gameTime").get<double>() - 3.0 / 60) < 1e-8, "Isolated world pause failed");
	const auto& passed = checkPlay.at("verification");
	check(passed.at("status") == "passed" && passed.at("frame") == 3 && passed.at("fromFrame") == 0 &&
			passed.at("checks").at(2).at("actual") == 2, "Play failed to measure input-driven movement");
	check(simulate("pause", J::object()).at("paused"), "Isolated pause failed");
	auto stopped = simulate("tick", {{"checks", movement}}).at("verification");
	check(stopped.at("frame") == 4 && stopped.at("fromFrame") == 3 && stopped.at("status") == "failed" &&
			stopped.at("checks").at(2).at("actual") == 0, "A stationary frame passed the movement check");
	auto unknown = J::array({{{"node", "missing"}, {"property", "x"}, {"min", 0}}});
	check(simulate("tick", {{"checks", unknown}}).at("verification").at("status") == "unverified",
		"A missing transform was measured as zero");
	auto errorRun = simulate("resume", {{"input", {{"key", {{"4", 1}}}}}, {"checks", J::array({movement.front()})}});
	check(errorRun.at("worldScale") == 2 && std::abs(errorRun.at("worldTime").get<double>() - 7.0 / 60) < 1e-8 &&
			std::abs(errorRun.at("gameTime").get<double>() - 6.0 / 60) < 1e-8, "Isolated tick or accelerated resume failed");
	check(errorRun.at("verification").at("status") == "failed" && errorRun.at("verification").at("scriptErrors") == 1 &&
			!errorRun.at("messages").dump().contains("Probe error"), "A script error was hidden by log rollover");
	puts("Verified input, frame deltas, stationary failure, missing target and retained script error count");
	simulate("stop", J::object());
	check(app.scene->Playing() && transform->rotation.y > 49.f && transform->rotation.y < 51.f, "Worker modified live Play");
	puts("Verified isolated compilation and independent Play while the live session was paused");
	run("stop", J::object());
	check(project.Reload(file, project.Buffers().at(file).revision).ok, "Unable to restore the saved script");
	const auto assembly = project.Assembly();
	check(editor.ai->SetAutomaticCompilation(true).empty(), "Unable to turn on isolated compilation");
	auto automatic = simulate("save_code", {{"path", file}});
	check(automatic.at("saved") && project.Assembly() == assembly && project.awaitingPublication &&
			editor.ai->SetAutomaticCompilation(false).empty(),
		"Automatic compilation replaced the live assembly");
	check(project.Compile(false).ok, "Unable to publish approved script");
	const auto package = simulate("build", J::object());
	check(std::filesystem::exists(Projects::FromUtf8(package.at("executable").get<std::string>())), "No background build output");
	puts("Verified stale save rejection, private inputs, automatic checks, live publication and background export");
	check(!editor.PanelByTitle("Code Editor")->enabled, "Script editing opened a hidden window");
	check(!editor.PanelByTitle("Hierarchy")->enabled, "Scene editing opened a hidden window");
	check(!command("delete_node", {{"node", id}}).approval.empty(), "Missing delete confirmation");
	check(!run("configuration", J::object()).contains("permissions"), "Exposed Ember settings");
	bool denied = false;
	try
	{
		run("configuration", {{"permissions", true}});
	}
	catch (const std::exception&)
	{
		denied = true;
	}
	check(denied, "An editor action changed Ember access");
	denied = false;
	try
	{
		run("read_code", {{"path", "Assets/../Project/Test.cs"}});
	}
	catch (const std::exception&)
	{
		denied = true;
	}
	check(denied, "An editor action accepted a non-asset path");
	const std::string packaged = "Packages/Primitives/EmberProbe.txt";
	GameFiles::Write(packaged, "engine resource");
	const auto native = run("read_code", {{"path", packaged}});
	check(native.at("text") == "engine resource" && native.at("readOnly") == true, "Ember could not read a package file");
	auto refuses = [&](const std::string& action, J args)
	{
		auto step = command(action, args);
		step.state = Ember::Step::Approved;
		try
		{
			commands.execute(step);
		}
		catch (const std::exception&)
		{
			return true;
		}
		return false;
	};
	check(refuses("edit_code", {{"path", packaged}, {"revision", "0"}, {"text", "changed"}}) &&
			refuses("save_code", {{"path", packaged}}) && refuses("delete_asset", {{"path", packaged}}) &&
			refuses("move_asset", {{"path", packaged}, {"to", "Assets/Tests/EmberProbe.txt"}}) &&
			refuses("create_text", {{"path", "Packages/Primitives/New.txt"}}),
		"Ember modified a package");
	check(refuses("read_code", {{"path", "Packages/../Project/Test.cs"}}) &&
			refuses("read_code", {{"path", "Packages/Primitives/Default.material"}}),
		"Ember read an unsupported package path");
	check(GameFiles::Read(packaged) == "engine resource", "Package file changed");
	std::filesystem::remove(packaged);

	// Assets can be bound by path, and a wrong or ambiguous value never changes the object.
	const std::string cubePath = "Packages/Primitives/cube.fbx";
	const std::string materialPath = "Packages/Primitives/Default.material";
	ResourceModel* cube = nullptr;
	for (auto* model : ResourceProperties::Instance()->GetResourcePool<ResourceModel>(RESOURCE_TYPE::MODEL))
	{
		if (model->GetAssetsFile() == cubePath) cube = model;
	}
	check(cube && cube->meshes.size() == 1, "Missing primitive cube");
	const auto cubeMesh = cube->meshes.front()->GetUUID();
	const auto pathProbe = run("create_node", {{"name", "Path probe"}, {"kind", "mesh"}}).at("id");
	auto bind = [&](const std::string& kind, const std::string& asset)
	{
		return J{{"node", pathProbe}, {"component", kind}, {"asset", asset}};
	};
	auto bound = [&](const std::string& value)
	{
		return run("inspect", {{"node", pathProbe}}).dump().contains(value);
	};
	check(refuses("bind_asset", bind("mesh", "197486a5-bd8f-4c9e-9c5e-1f9d5f1c4b2a")) &&
			refuses("bind_asset", bind("mesh", "Packages/Primitives/Missing.fbx")) &&
			refuses("bind_asset", bind("mesh", materialPath)),
		"Ember bound an unknown mesh");
	cube->meshes.push_back(cube->meshes.front());
	const bool ambiguous = refuses("bind_asset", bind("mesh", cubePath));
	cube->meshes.pop_back();
	check(ambiguous && !bound(cubeMesh), "Ember guessed between several meshes");
	run("bind_asset", bind("mesh", cubePath));
	check(bound(cubeMesh), "Ember could not bind a mesh by path");
	run("bind_asset", bind("mesh", cubeMesh));
	check(bound(cubeMesh), "Ember could not bind a mesh by ID");
	run("bind_asset", bind("material", materialPath));
	check(!refuses("material", {{"node", pathProbe}}), "Ember could not bind a material by path");

	// Shader properties, material edits and lights.
	check(run("shaders", J::object()).dump().contains("Lightsteam/Unlit"), "Ember could not list shaders");
	const std::string shaderPath = "Assets/EmberProbe.shader";
	auto createShader = command("create_shader", {{"path", shaderPath}});
	check(!createShader.approval.empty(), "Missing shader creation approval");
	createShader.state = Ember::Step::Approved;
	commands.execute(createShader);
	auto shaderSource = run("read_code", {{"path", shaderPath}});
	auto goodSource = shaderSource.at("text").get<std::string>();
	auto brokenSource = goodSource;
	constexpr std::string_view fragmentReturn = "return surface;";
	const auto statement = brokenSource.find(fragmentReturn);
	check(statement != std::string::npos, "Missing fragment return in shader template");
	const auto line = 1 + std::count(brokenSource.begin(), brokenSource.begin() + statement, '\n');
	brokenSource.replace(statement, fragmentReturn.size(), "return unknownColor;");
	auto saveShader = [&](const std::string& text)
	{
		auto current = run("read_code", {{"path", shaderPath}});
		run("edit_code", {{"path", shaderPath}, {"revision", current.at("revision")}, {"text", text}});
		auto saveStep = command("save_code", {{"path", shaderPath}});
		saveStep.approval = commands.review(saveStep);
		check(!saveStep.approval.empty(), "Missing shader save approval");
		saveStep.state = Ember::Step::Approved;
		commands.execute(saveStep);
	};
	bool reported = false;
	try
	{
		saveShader(brokenSource);
	}
	catch (const Ember::CompilerIssue& error)
	{
		const std::string message = error.what();
		reported = message.contains(shaderPath + ":" + std::to_string(line) + ":") && message.contains("unknownColor");
	}
	auto brokenShader = run("shaders", {{"shader", shaderPath}});
	check(reported && brokenShader.contains("error") && !brokenShader.at("properties").empty(),
		"Ember lost the compile diagnostic or last working shader");
	saveShader(goodSource);
	check(!run("shaders", {{"shader", shaderPath}}).contains("error"), "Ember shader repair failed");
	puts("PASS Ember shader creation, DXC source diagnostics and repair");
	auto lit = run("shaders", {{"shader", "Lightsteam/Lit"}}).at("properties");
	auto smoothness = std::ranges::find_if(lit, [](auto& entry) { return entry.at("name") == "smoothness"; });
	check(smoothness != lit.end() && smoothness->at("type") == "Range" && smoothness->at("range").size() == 2, "Missing shader property details");
	check(refuses("material", {{"node", pathProbe}, {"properties", {{"smoothness", 0.25}}}}), "Ember changed a package material");
	const auto packagedSurface = run("material", {{"node", pathProbe}});
	const auto privateSurface = run("material", {{"node", pathProbe}, {"makeUnique", true}});
	check(privateSurface.at("editable") && privateSurface.at("id") != packagedSurface.at("id") &&
		privateSurface.at("properties") == packagedSurface.at("properties") &&
		run("material", {{"node", pathProbe}}).at("id") == privateSurface.at("id"),
		"Ember did not copy and assign a package material");
	const std::string ownMaterial = "Assets/EmberSurface.material";
	run("create_material", {{"path", ownMaterial}, {"properties", {{"color", {1, 0.5, 0, 1}}}}});
	run("bind_asset", bind("material", ownMaterial));
	run("material", {{"node", pathProbe}, {"properties", {{"smoothness", 0.25}, {"albedo", "gray"}}}, {"blend", "Alpha"}});
	auto written = J::parse(GameFiles::Read(ownMaterial));
	check(written.at("Properties").at("smoothness") == 0.25 && written.at("Properties").at("albedo") == "gray" &&
			written.at("Properties").contains("color") && written.at("State").at("Blend") == "Alpha",
		"Ember material edit was not saved");
	check(refuses("material", {{"path", ownMaterial}, {"properties", {{"smoothness", 5}}}}) &&
			refuses("material", {{"path", ownMaterial}, {"properties", {{"metallic", 1}}}}) &&
			refuses("material", {{"path", ownMaterial}, {"properties", {{"color", 1}, {"smoothness", 0.5}}}}) &&
			J::parse(GameFiles::Read(ownMaterial)) == written,
		"Ember saved an invalid material edit");
	{
		const auto other = run("create_node", {{"name", "Other surface"}, {"kind", "mesh"}}).at("id");
		run("bind_asset", {{"node", other}, {"component", "material"}, {"asset", ownMaterial}});
		const auto shared = run("material", {{"node", other}});
		auto& access = FileSystemProperties::Instance()->rootFolder->access;
		const auto previousAccess = access;
		access &= ~FolderAccess::AIWrite;
		const bool denied = refuses("material", {{"node", other}, {"makeUnique", true}});
		access = previousAccess;
		check(denied, "Make Unique bypassed Ember folder permissions");
		check(refuses("material", {{"node", other}, {"makeUnique", true}, {"properties", {{"smoothness", 5}}}}) &&
			run("material", {{"node", other}}).at("id") == shared.at("id") && !std::filesystem::exists("Assets/EmberSurface 1.material"),
			"An invalid unique material edit created or assigned an asset");
		const auto copy = run("material", {{"node", other}, {"makeUnique", true}, {"properties", {{"smoothness", 0.75}}}});
		const auto copyPath = copy.at("material").get<std::string>();
		const auto saved = J::parse(GameFiles::Read(copyPath));
		check(copy.at("id") != shared.at("id") && copy.at("id") == run("material", {{"node", other}}).at("id") &&
			copy.at("id") == J::parse(GameFiles::Read(copyPath + ".meta")).at("UUID") &&
			saved.at("Properties").at("smoothness") == 0.75 && saved.at("Properties").at("albedo") == "gray" &&
			saved.at("State") == written.at("State") && run("material", {{"node", pathProbe}}) == shared &&
			J::parse(GameFiles::Read(ownMaterial)) == written, "Ember changed the shared material while making a unique copy");
		check(!refuses("delete_node", {{"node", other}}), "Could not remove material test object");
		puts("PASS Ember Make Unique, package copy, independent properties, bindings and invalid edits");
	}
	const std::string feedPath = "Assets/Monitor.rendertexture";
	run("create_render_texture", {{"path", feedPath}, {"properties", {{"width", 512}, {"height", 256}}}});
	run("create_skybox", {{"path", "Assets/Sunset.skybox"}});
	auto feed = run("camera_asset", {{"path", feedPath}, {"properties", {{"interval", 4}, {"updateMode", 1}}}});
	check(feed.at("width") == 512 && feed.at("interval") == 4, "Render texture import or update failed");
	auto monitor = run("create_node", {{"name", "Security camera"}, {"kind", "camera"}}).at("id");
	check(!run("audio", {{"node", monitor}, {"component", "AudioListener"}}).at("overrideCamera").get<bool>(), "Default listener");
	auto sourceId = run("add_component", {{"node", monitor}, {"component", "AudioSource"}}).at("instanceId");
	run("add_component", {{"node", monitor}, {"component", "AudioSource"}});
	check(refuses("audio", {{"node", monitor}, {"component", "AudioSource"}}), "Ambiguous source edit");
	run("audio", {{"node", monitor}, {"component", "AudioSource"}, {"instance", sourceId},
		{"properties", {{"clip", "Assets/Signal.wav"}, {"playOnAwake", true}, {"loop", true}, {"timeMode", "Game"}}}});
	run("create_playlist", {{"path", "Assets/Score.playlist"}, {"properties",
		{{"tracks", J::array({{{"clip", "Assets/Signal.wav"}, {"fade", 0}, {"volume", .5}}})}}}});
	run("add_component", {{"node", monitor}, {"component", "MusicPlayer"}});
	run("audio", {{"node", monitor}, {"component", "MusicPlayer"}, {"properties", {{"playlist", "Assets/Score.playlist"}}}});

	auto lens = run("camera", {{"node", monitor}, {"targetTexture", feedPath}, {"renderMode", 2},
		{"projection", 1}, {"skybox", "Assets/Sunset.skybox"}, {"viewport", {0, 0, .5, 1}}});
	check(lens.at("targetTexture") != "" && lens.at("projection") == 1 && lens.at("skybox") != "" &&
		refuses("camera", {{"node", monitor}, {"main", true}}), "Camera settings or target validation failed");
	run("material", {{"path", ownMaterial}, {"properties", {{"albedo", feedPath}}}});
	check(J::parse(GameFiles::Read(ownMaterial)).at("Properties").at("albedo") == lens.at("targetTexture"), "Camera feed material");
	{
		auto* texture = CameraAsset::Find(lens.at("targetTexture"), RESOURCE_TYPE::RENDER_TEXTURE);
		check(texture, "Missing Ember Render Texture");
		Camera source;
		source.Configure({{"targetTexture", texture->GetUUID()}, {"renderMode", 2}, {"background", {1, 0, 0, 1}}});
		auto frame = Graphics::BeginFrame();
		check(frame.Recording(), "Missing feed test frame");
		Renderer::RenderFeeds({&source}, {});
		Graphics::Present(frame, nullptr);
		auto live = texture->image;
		auto updated = texture->lastUpdate;
		check(Graphics::ReadCenter(live) == 0xff0000ff, "Missing live camera image");

		run("camera", {{"node", monitor}, {"cullingMask", 0}, {"viewport", {0, 0, 1, 1}}, {"background", {0, 1, 0, 1}}});
		auto audioChecks = J::array({
			{{"node", monitor}, {"property", "audioPlaying"}, {"expected", true}},
			{{"node", monitor}, {"property", "audioPlayCount"}, {"min", 2}},
			{{"node", monitor}, {"property", "audioTime"}, {"min", .01}},
			{{"node", monitor}, {"property", "musicPlaying"}, {"expected", true}}});
		auto audioResult = simulate("play", {{"frames", 3}, {"checks", audioChecks}});
		check(audioResult.at("verification").at("status") == "passed" && audioResult.at("audio").at("device") == "Silent",
			"Silent audio playback and music check failed");
		auto* preview = commands.simulation(91);
		check(preview, "Missing feedback preview");
		auto capture = [&](int passes)
		{
			Ember::Step step{"screenshot", {{"window", "Game"}, {"view", "private"}, {"mode", "viewport"}}};
			Ember::Picture picture;
			for (int pass = 0; pass < passes; ++pass)
			{
				auto draw = Graphics::BeginFrame();
				check(draw.Recording(), "Missing private camera frame");
				commands.capture(91, step, Ember::Access::defaults, picture);
				Graphics::Present(draw, nullptr);
			}
			commands.cancelCapture(91);
			check(texture->image == live && texture->lastUpdate == updated && Graphics::ReadCenter(live) == 0xff0000ff,
				"Private capture changed the live camera");
		};
		capture(1);
		{
			Ember::PreviewScope scope(*preview);
			check(texture->image != live && texture->lastUpdate == updated && Graphics::ReadCenter(texture->image) == 0xff0000ff,
				"Private capture failed to retain the interval feed");
		}
		simulate("tick", {{"frames", 11}});
		for (int repeat = 0; repeat < 2; ++repeat)
		{
			capture(repeat == 0 ? 2 : 1);
			Ember::PreviewScope scope(*preview);
			check(texture->lastUpdate == updated + 12 && Graphics::ReadCenter(texture->image) == 0xff00ff00,
				"Isolated feed advanced on editor time or skipped an intermediate update");
		}
		simulate("stop", J::object());
		check(!commands.simulation(91), "Feedback outlived isolated Play");
		puts("PASS Isolated feed cadence, repeated capture, live image isolation and Stop");
	}
	check(!refuses("delete_node", {{"node", monitor}}), "Could not remove the test camera");
	puts("PASS Ember camera, projection, skybox, Render Texture, audio components and silent playlist checks");
	const auto group = run("create_node", {{"name", "Logic group"}, {"kind", "empty"}});
	const auto pivot = run("create_node", {{"name", "Pivot"}, {"kind", "spatial"}, {"parent", group.at("id")}});
	check(group.at("hasTransform") == false && pivot.at("hasTransform") == true, "Incorrect node presets");
	check(refuses("transform", {{"node", group.at("id")}, {"position", {1, 0, 0}}}), "Empty node accepted a position");
	run("transform", {{"node", pivot.at("id")}, {"position", {1, 0, 0}}});
	const auto legacyDelete = command("delete_object", {{"object", group.at("id")}});
	check(legacyDelete.action == "delete_node" && legacyDelete.args.at("node") == group.at("id") &&
		!legacyDelete.approval.empty(), "Legacy deletion lost its target or approval");
	check(!refuses("delete_node", {{"node", group.at("id")}}), "Could not remove the test nodes");
	const auto lamp = run("create_node", {{"name", "Lamp"}, {"kind", "light"}}).at("id");
	auto lampSettings = run("light", {{"node", lamp}, {"type", "Spot"}, {"color", {1, 0, 0}}, {"intensity", 3}});
	check(lampSettings.at("type") == "Spot" && lampSettings.at("intensity") == 3 && refuses("light", {{"node", lamp}, {"intensity", -1}}),
		"Ember light edit");
	check(run("scene_lighting", {{"ambient", {0, 0, 0}}}).at("ambient").at(0) == 0, "Ember ambient edit");
	check(!refuses("delete_node", {{"node", lamp}}), "Could not remove the test light");
	puts("PASS shader properties, material edits, package protection and lights through Ember");
	check(!refuses("delete_node", {{"node", pathProbe}}), "Could not remove the path probe");

	// Physics components, project physics settings and a simulation in the background worker.
	const auto floor = run("create_node", {{"name", "Physics floor"}, {"kind", "mesh"}}).at("id");
	run("bind_asset", {{"node", floor}, {"component", "mesh"}, {"asset", "Packages/Primitives/plane.fbx"}});
	run("transform", {{"node", floor}, {"position", {500, 0, 0}}, {"scale", {10, 1, 10}}});
	run("add_component", {{"node", floor}, {"component", "MeshCollider"}});
	const auto crate = run("create_node", {{"name", "Physics crate"}}).at("id");
	run("transform", {{"node", crate}, {"position", {500, 5, 0}}});
	const auto box = run("add_component", {{"node", crate}, {"component", "BoxCollider"}});
	check(box.at("size") == J::array({1, 1, 1}) && box.at("friction").get<float>() == .6f, "Ember collider defaults");
	run("add_component", {{"node", crate}, {"component", "rigidbody"}});
	const auto rigidbody = run("physics", {{"node", crate}, {"component", "rigidbody"}, {"mass", 5}, {"constraints", 56}});
	check(rigidbody.at("mass") == 5 && rigidbody.at("constraints") == 56 && rigidbody.at("useGravity") == true, "Ember rigidbody edit");
	const auto second = run("add_component", {{"node", crate}, {"component", "BoxCollider"}}).at("instanceId");
	check(refuses("physics", {{"node", crate}, {"component", "BoxCollider"}, {"trigger", true}}), "Ember guessed between several colliders");
	const auto edited = run("physics", {{"node", crate}, {"component", "BoxCollider"}, {"instance", second}, {"center", {0, 1, 0}}, {"trigger", true}});
	check(edited.at("center") == J::array({0, 1, 0}) && edited.at("trigger") == true, "Ember collider edit");
	check(refuses("physics", {{"node", crate}, {"component", "rigidbody"}, {"weight", 2}}) &&
			refuses("physics", {{"node", crate}, {"component", "rigidbody"}, {"angularDamping", 1}, {"mass", -1}}) &&
			refuses("physics", {{"node", crate}, {"component", "character"}}) &&
			refuses("add_component", {{"node", crate}, {"component", "rigidbody"}}) &&
			refuses("remove_component", {{"node", crate}, {"component", "transform"}}) &&
			run("physics", {{"node", crate}, {"component", "rigidbody"}}) == rigidbody,
		"Ember accepted an invalid physics edit");
	const auto hinge = run("add_component", {{"node", crate}, {"component", "HingeJoint"}});
	check(hinge.at("connected") == "world" && refuses("remove_component", {{"node", crate}, {"component", "rigidbody"}}), "Ember removed a body that a joint needs");
	check(run("physics", {{"node", crate}, {"component", "HingeJoint"}, {"connected", floor}, {"axis", {0, 1, 0}}}).at("connected") == floor &&
			refuses("physics", {{"node", crate}, {"component", "HingeJoint"}, {"connected", "missing"}}) &&
			run("physics", {{"node", crate}, {"component", "HingeJoint"}, {"connected", "world"}}).at("connected") == "world",
		"Ember joint edit");
	check(!refuses("remove_component", {{"node", crate}, {"component", "HingeJoint"}}) &&
			!refuses("remove_component", {{"node", crate}, {"component", "BoxCollider"}, {"instance", second}}),
		"Ember could not remove a joint or collider");
	const auto chain = run("procedure", J::parse(R"({"steps":[
		{"action":"create_node","args":{"name":"Physics chain","kind":"spatial","folder":[]},"as":"chain"},
		{"for":"i","count":3,"steps":[
			{"action":"create_node","args":{"name":{"concat":["Link_","$i"]},"parent":"$chain"},"as":"link"},
			{"action":"add_component","args":{"node":"$link","component":"BallJoint"}},
			{"action":"physics","args":{"node":"$link","component":"rigidbody","mass":{"+":["$i",1]}}},
			{"action":"physics","args":{"node":"$link","component":"BallJoint","connected":"$chain","anchor":[0,1,0]}}
		]}]})"));
	check(chain.at("actions").at("physics") == 6, "Ember physics procedure");

	const auto parent = run("create_node", {{"name", "Check parent"}, {"kind", "spatial"}}).at("id");
	const auto child = run("create_node", {{"name", "Check child"}, {"kind", "spatial"}, {"parent", parent}}).at("id");
	run("transform", {{"node", parent}, {"position", {10, 0, 0}}});
	run("transform", {{"node", child}, {"position", {2, 0, 0}}});
	run("set_active", {{"node", parent}, {"active", false}});
	const auto physicsSettings = run("project_settings", J::object()).at("game");
	auto setGravity = [&](const J& gravity)
	{
		Ember::Conversation chat;
		chat.id = 91;
		chat.turns.emplace_back();
		auto step = command("project_settings", {{"game", {{"gravity", gravity}}}});
		step.actor = chat.id;
		commands.record(chat, step, true);
		const auto result = commands.execute(step);
		commands.record(chat, step, false);
		return result;
	};
	check(setGravity({0, -20, 0}).at("game").at("gravity").at(1) == -20, "Ember gravity edit");
	auto height = [&](const J& reply)
	{
		for (auto& row : reply.at("nodes"))
		{
			if (row.at("UUID") == crate) return row.at("Components").at(0).at("Position").at(1).get<float>();
		}
		throw std::runtime_error("The worker lost the crate");
	};
	const auto hierarchyChecks = J::array({
		{{"node", child}, {"property", "active"}, {"expected", false}},
		{{"node", child}, {"property", "x"}, {"min", 11.99}, {"max", 12.01}}});
	const auto initial = simulate("play", {{"frames", 30}, {"checks", hierarchyChecks}});
	check(initial.at("verification").at("status") == "passed", "Play ignored the parent transform or active state");
	const float falling = height(initial);
	const auto bounds = J::array({{{"node", crate}, {"property", "y"}, {"min", .48}, {"max", .52}}});
	const auto settled = simulate("tick", {{"frames", 120}, {"checks", bounds}});
	const float resting = height(settled);
	const auto& measured = settled.at("verification");
	check(measured.at("frame") == 150 && measured.at("status") == "passed" &&
			measured.at("checks").front().at("actual").get<float>() == resting, "Incorrect measured crate height");
	setGravity(physicsSettings.at("gravity"));
	bool stalePhysics = false;
	try
	{
		simulate("tick", {{"checks", bounds}});
	}
	catch (const std::runtime_error& error)
	{
		stalePhysics = std::string_view(error.what()).contains("Inputs changed");
	}
	check(stalePhysics, "Play accepted measurements from obsolete physics settings");
	simulate("stop", J::object());
	printf("Background physics: %.3f m after half a second, %.3f m at rest\n", falling, resting);
	check(falling > 2.2f && falling < 2.7f, "The worker ignored the project gravity");
	check(resting > .48f && resting < .52f, "The worker lost the mesh collider");
	for (auto& name : {"Physics floor", "Physics crate", "Physics chain", "Check parent"})
	{
		check(!refuses("delete_node", {{"node", name}}), "Could not remove the physics objects");
	}
	puts("Verified Ember physics components, settings and background simulation");
	puts("Asset paths, resource IDs, unknown assets and ambiguous models passed");
	auto& chatSession = editor.ember->chatSession;
	namespace fs = std::filesystem;
	check(fs::exists("AGENTS.md"), "Missing project instructions file");
	auto defaults = GameFiles::Binaries() / "Resources/Defaults/skills";
	check(Ember::InspectSkill(defaults / "grilling").title == "Grilling" &&
			Ember::InspectSkill(defaults / "karpathy-guidelines").name == "karpathy-guidelines",
		"Default skills or metadata missing");
	check(Ember::Local(Ember::Provider::Ollama) && !Ember::Local(Ember::Provider::OpenCode),
		"Local and hosted provider settings disagree with the connection type");
	const auto engineVersion = Projects::EngineVersion();
	const auto major = std::to_string(ENGINE_VERSION_MAJOR);
	const auto minor = std::to_string(ENGINE_VERSION_MINOR);
	const auto patch = std::to_string(ENGINE_VERSION_PATCH);
	const auto nextMinor = major + "." + std::to_string(ENGINE_VERSION_MINOR + 1) + "." + patch;
	check(engineVersion == major + "." + minor + "." + patch, "Engine version is not major.minor.patch");
	check(Projects::MatchesEngineVersion(engineVersion) && Projects::MatchesEngineVersion(engineVersion + ".0") &&
		Projects::MatchesEngineVersion("0" + major + ".0" + minor + ".0" + patch), "Equivalent engine versions were rejected");
	check(Projects::MatchesEngineVersion(major + "." + minor) == (ENGINE_VERSION_PATCH == 0),
		"Incorrect legacy major.minor version comparison");
	check(!Projects::MatchesEngineVersion(std::to_string(ENGINE_VERSION_MAJOR + 1) + "." + minor + "." + patch) &&
		!Projects::MatchesEngineVersion(nextMinor) &&
		!Projects::MatchesEngineVersion(major + "." + minor + "." + std::to_string(ENGINE_VERSION_PATCH + 1)) &&
		!Projects::MatchesEngineVersion(engineVersion + "-dev"), "A different engine version was accepted");
	check(Projects::CompareVersions("0.10", "0.2") > 0 && Projects::CompareVersions("01.2", "1.02.0") == 0 &&
		Projects::CompareVersions("4294967296", "4294967295") > 0, "Incorrect numeric version ordering");
	check(Projects::CompareVersions("2", "11-dev") < 0 && Projects::CompareVersions("11-dev", "10") > 0 &&
		Projects::CompareVersions("1..0", "1.0") != 0, "Malformed versions must sort separately from numbers");
	const auto versionProject = fs::absolute("Version Probe");
	fs::create_directories(versionProject);
	GameFiles::Write(versionProject / Projects::manifestFile,
		J{{"format", 1}, {"name", "Version Probe"}, {"engineVersion", nextMinor}, {"note", "keep"}}.dump(2));
	Projects::UpdateEngineVersion(versionProject);
	const auto updated = J::parse(GameFiles::Read(versionProject / Projects::manifestFile));
	check(updated.at("engineVersion") == engineVersion && updated.value("note", "") == "keep",
		"Opening an old project did not update its engine version");
	fs::remove_all(versionProject);
	puts("PASS project engine version comparisons and manifest updates");
	auto original = fs::absolute("Original");
	fs::create_directories(original / "Assets");
	fs::create_directories(original / "Project");
	fs::create_directories(original / "Ember's Vault");
	Projects::WriteManifest(original, "Original");
	GameFiles::Write(original / "AGENTS.md", "Use $grilling");
	GameFiles::Write(original / "Ember's Vault" / "marker.txt", "test");
	GameFiles::Write(original / "Evolve Ember" / "result.md", "practice");
	auto included = Projects::Duplicate(original, fs::absolute("Include"), "Include");
	auto excluded = Projects::Duplicate(original, fs::absolute("Exclude"), "Exclude", Projects::CopyMode::WithoutVault);
	auto practice = Projects::Duplicate(original, fs::absolute("Practice"), "Practice", Projects::CopyMode::Practice);
	check(fs::exists(included / "Evolve Ember/result.md") && fs::exists(excluded / "Evolve Ember/result.md") &&
		!fs::exists(practice / "Evolve Ember") && !fs::exists(practice / "Ember's Vault"), "Incorrect practice copy contents");
	check(GameFiles::Read(included / "AGENTS.md") == "Use $grilling" && GameFiles::Read(excluded / "AGENTS.md") == "Use $grilling",
		"Missing instructions in project copy");
	check(GameFiles::Read(included / "Ember's Vault" / "marker.txt") == "test" &&
			!fs::exists(excluded / "Ember's Vault" / "marker.txt"),
		"Project Vault duplication option failed.");
	auto& vault = chatSession.vault;
	check(vault.Enabled(), "Vault failed to open.");
	auto& hidden = vault.Store("Private.txt", "Private practice data");
	chatSession.Transfer(hidden.id, "Evolve Ember/Private.txt");
	Ember::Request hiddenRequest;
	bool refusedAttachment = false;
	try
	{
		vault.Append(hiddenRequest, {}, {hidden.id});
	}
	catch (const std::exception& error)
	{
		refusedAttachment = std::string_view(error.what()).contains("not available to Ember");
	}
	check(refusedAttachment && hiddenRequest.input.empty(), "A Vault link exposed a private Library file.");
	auto& invalid = vault.Store("Bad.png", "invalid image");
	try
	{
		chatSession.Transfer(invalid.id, "Assets/Bad.png");
	}
	catch (const std::exception&)
	{
	}
	check(std::filesystem::exists(vault.Path(invalid)) && !std::filesystem::exists("Assets/Bad.png"),
		"Failed import lost a file.");
	vault.Erase(invalid.id);
	auto& shader = vault.Store("Broken.shader", "invalid shader");
	try
	{
		chatSession.Transfer(shader.id, "Assets/Tests/Broken.shader");
	}
	catch (const std::exception&)
	{
	}
	check(fs::exists(vault.Path(shader)) && !fs::exists("Assets/Tests/Broken.shader") &&
			!fs::exists("Assets/Tests/Broken.shader.meta"),
		"Failed shader import was not rolled back.");
	vault.Erase(shader.id);
	auto& script = vault.Store("FromChat.cs", "// Script from Ember");
	auto previous = vault.Path(script);
	auto authored = GameFiles::Read(file);
	try
	{
		chatSession.Transfer(script.id, file);
	}
	catch (const std::exception&)
	{
	}
	check(fs::exists(previous) && GameFiles::Read(file) == authored, "Import replaced an existing file.");
	chatSession.Transfer(script.id, "Assets/Tests/FromChat.cs");
	check(!std::filesystem::exists(previous) && script.asset == project.Buffers().at("Assets/Tests/FromChat.cs").id,
		"Script was not moved into the Library.");
	auto moved = project.Relocate("Assets/Tests/FromChat.cs", project.Buffers().at("Assets/Tests/FromChat.cs").revision, "Assets/Tests/Renamed.cs");
	check(moved.ok && vault.Path(script) == "Assets/Tests/Renamed.cs", "Chat link did not follow Library rename.");
	auto& ref = vault.Attach("Assets/Tests/Renamed.cs");
	check(ref.id == script.id && ref.name == "Renamed.cs" &&
			ref.Needs() == (Ember::Access::Library | Ember::Access::Code),
		"Library reference lost name or permissions.");
	Ember::Picture image{4, 4, std::vector<unsigned char>(64, 255)};
	auto& picture = vault.Store("Preview.png", image.Png());
	previous = vault.Path(picture);
	chatSession.Transfer(picture.id, "Assets/Tests/Preview.png");
	check(!std::filesystem::exists(previous) && vault.Path(picture) == "Assets/Tests/Preview.png", "Texture transfer failed.");
	const std::string notes = "Assets/Tests/Design.MD";
	const std::string body = "# Plan\n- [x] *Done*\n[Link](https://example.org)\n"
							 "| A | B |\n| --- | --- |\n| Left | Right |\n![Image](Preview.png)";
	auto& note = vault.Store("Design.MD", "# Draft");
	chatSession.Transfer(note.id, notes);
	check(vault.Path(note) == notes && fs::exists(notes + ".meta"), "Markdown Vault transfer failed");
	auto draft = run("read_code", {{"path", notes}});
	auto change = command("edit_code", {{"path", notes}, {"revision", draft.at("revision")}, {"text", body}});
	commands.execute(change);
	check(!commands.review(change).empty() && GameFiles::Read(notes) == "# Draft", "Missing dirty document review");
	auto persist = command("save_code", {{"path", notes}});
	check(!commands.review(persist).empty(), "Missing Markdown save approval");
	commands.execute(persist);
	check(GameFiles::Read(notes) == body, "Markdown save failed");
	const std::string movedNote = "Assets/Tests/Plan.MD";
	commands.execute(command("move_asset", {{"path", notes}, {"to", movedNote}}));
	check(vault.Path(note) == movedNote && run("read_code", {{"path", movedNote}}).at("text") == body,
		"Markdown move lost its link or contents");
	auto create = command("create_markdown", {{"path", "Assets/Tests/Blank.markdown"}});
	check(!create.approval.empty(), "Missing Markdown create approval");
	commands.execute(create);
	check(fs::file_size("Assets/Tests/Blank.markdown") == 0, "Empty document creation failed");
	GameFiles::Write("External.Markdown", "external");
	commands.execute(command("import_asset", {{"source", Projects::Utf8(fs::absolute("External.Markdown"))}, {"path", "Assets/Tests/External.markdown"}}));
	check(GameFiles::Read("Assets/Tests/External.markdown") == "external", "Markdown import failed");
	auto* destination = FileSystemProperties::Instance()->currentFolder;
	const auto dropped = destination->path + "/Dropped.MD";
	GameFiles::Write("Dropped.MD", "");
	app.fileSystem->DragAndDrop(Projects::Utf8(fs::absolute("Dropped.MD")));
	GameFiles::Write("Dropped.MD", "replacement");
	app.fileSystem->DragAndDrop(Projects::Utf8(fs::absolute("Dropped.MD")));
	check(fs::file_size(dropped) == 0, "Markdown drop failed or overwrote an existing document");
	auto& imports = editor.imports;
	check(imports.pending.size() == 1, "Missing document import conflict");
	imports.Resolve(LibraryImport::Choice::Skip);
	check(fs::file_size(dropped) == 0 && imports.pending.empty(), "Skip replaced a document");
	{
		const auto folder = destination->path;
		const auto target = folder + "/DropTest.cs";
		const auto source = Projects::Utf8(fs::absolute("DropTest.cs"));
		GameFiles::Write("DropTest.cs", "// original");
		app.fileSystem->DragAndDrop(source);
		check(project.Refresh().ok && fs::exists(target + ".meta"), "Script drop failed");
		const auto metadata = GameFiles::Read(target + ".meta");
		GameFiles::Write("DropTest.cs", "// updated");
		app.fileSystem->DragAndDrop(source);
		app.fileSystem->DragAndDrop(source);
		check(imports.pending.size() == 2 && GameFiles::Read(target) == "// original", "Drop overwrote a script before confirmation");
		imports.Resolve(LibraryImport::Choice::KeepBoth);
		check(GameFiles::Read(folder + "/DropTest 1.cs") == "// updated" && GameFiles::Read(target) == "// original" &&
			GameFiles::Read(target + ".meta") == metadata, "Keep Both changed the original script");
		imports.Resolve(LibraryImport::Choice::Replace);
		check(imports.pending.empty() && GameFiles::Read(target) == "// updated" &&
			GameFiles::Read(target + ".meta") == metadata, "Replace lost the script ID or contents");
		const auto copy = folder + "/DropTest 1.cs";
		const auto copyId = project.Buffers().at(copy).id;
		check(!copyId.empty() && copyId != project.Buffers().at(target).id, "Keep Both reused a script ID");
		editor.history->Request(0, false);
		check(GameFiles::Read(target) == "// original" && project.Buffers().at(copy).id == copyId,
			"Undo did not restore just the replaced script");
		editor.history->Request(0, true);
		check(GameFiles::Read(target) == "// updated" && project.Buffers().at(copy).id == copyId,
			"Redo did not restore just the imported script");
		app.fileSystem->DragAndDrop(source);
		GameFiles::Write("DropTest.cs", "// changed after review");
		imports.Resolve(LibraryImport::Choice::Replace);
		check(!imports.error.empty() && GameFiles::Read(target) == "// updated", "A changed source bypassed import review");
		imports.error.clear();
		check(project.Edit(target, project.Buffers().at(target).revision, "// draft").ok, "Could not edit dropped script");
		app.fileSystem->DragAndDrop(source);
		imports.Resolve(LibraryImport::Choice::Replace);
		check(!imports.error.empty() && project.Buffers().at(target).text == "// draft" && GameFiles::Read(target) == "// updated",
			"Drop replaced unsaved changes");
		imports.error.clear();
		check(project.Edit(target, project.Buffers().at(target).revision, "// updated").ok, "Could not restore script buffer");
		const auto texture = folder + "/Stone.png";
		const auto original = image.Png();
		GameFiles::Write("Stone.png", original);
		app.fileSystem->DragAndDrop(Projects::Utf8(fs::absolute("Stone.png")));
		editor.history->Begin();
		const auto textureId = J::parse(GameFiles::Read(texture + ".meta")).at("UUID");
		auto replacement = image;
		replacement.rgba.front() = 0;
		GameFiles::Write("Stone.png", replacement.Png());
		app.fileSystem->DragAndDrop(Projects::Utf8(fs::absolute("Stone.png")));
		check(!imports.pending.empty() && GameFiles::Read(texture) == original, "PNG drop bypassed review");
		imports.Resolve(LibraryImport::Choice::Replace);
		check(GameFiles::Read(texture) == GameFiles::Read("Stone.png") &&
			J::parse(GameFiles::Read(texture + ".meta")).at("UUID") == textureId, "PNG replacement lost the asset ID");
		puts("Verified Explorer drop conflicts, queue, Skip, Keep Both, Replace and stale source protection");
	}
	printf("Markdown import, approval, editing, saving and rename passed\n");
	const std::string plain = "Assets/Tests/Draft.TXT";
	const std::string literal = "# Heading\n**literal** [link](https://example.org)\n- [ ] task";
	auto& txt = vault.Store("Draft.TXT", literal);
	chatSession.Transfer(txt.id, plain);
	check(txt.Needs() == (Ember::Access::Library | Ember::Access::Code) && fs::exists(plain + ".meta"),
		"TXT Vault transfer lost metadata or permissions");
	auto originalText = run("read_code", {{"path", plain}});
	check(originalText.at("text") == literal, "TXT changed on import");
	auto editText = command("edit_code", {{"path", plain}, {"revision", originalText.at("revision")}, {"text", literal + "!"}});
	commands.execute(editText);
	auto saveText = command("save_code", {{"path", plain}});
	check(!commands.review(editText).empty() && !commands.review(saveText).empty(), "Missing TXT review");
	commands.execute(saveText);
	const std::string renamed = "Assets/Tests/Notes.TXT";
	commands.execute(command("move_asset", {{"path", plain}, {"to", renamed}}));
	check(vault.Path(txt) == renamed && GameFiles::Read(renamed) == literal + "!", "TXT save or move failed");
	{
		const std::string sheet = "Assets/Tests/Menu.lssui";
		commands.execute(command("create_text", {{"path", sheet}, {"text", "Button { opacity: 0.8; }"}}));
		auto source = run("read_code", {{"path", sheet}});
		const std::string updated = "Button { opacity: 0.5; }";
		auto edit = command("edit_code", {{"path", sheet}, {"revision", source.at("revision")}, {"text", updated}});
		check(commands.execute(edit).at("valid") == true, "Stylesheet edit failed");
		commands.execute(command("save_code", {{"path", sheet}}));
		check(GameFiles::Read(sheet) == updated, "Ember failed to save UI stylesheet");
		auto canvas = run("create_node", {{"kind", "ui"}, {"preset", "Canvas"}, {"name", "Menu"}}).at("id");
		auto button = run("create_node", {{"kind", "ui"}, {"preset", "Button"}, {"parent", canvas}, {"name", "Start"}}).at("id");
		auto fields = run("ui", {{"node", button}, {"component", "RectTransform"}, {"properties", {{"width", 275}}}});
		check(fields.at("width") == 275, "Ember failed to configure UI node");
		auto style = [&](const std::string& value)
		{
			return J{{"node", canvas}, {"component", "Canvas"}, {"properties", {{"style", value}}}};
		};
		const auto sheetId = run("ui", style(sheet)).at("style").get<std::string>();
		check(sheetId != sheet && ResourceProperties::Instance()->Find<Resource>(sheetId.c_str()), "Ember saved a stylesheet path instead of its ID");
		check(run("ui", style(sheetId)).at("style") == sheetId, "Ember rejected a stylesheet ID");
		check(refuses("ui", style("Assets/Tests/Missing.lssui")) && refuses("ui", style(plain)), "Ember accepted an invalid stylesheet");
		const std::string path = "Assets/Tests/Start.prefab";
		auto create = command("create_ui_prefab", {{"node", button}, {"path", path}});
		check(!create.approval.empty(), "Missing UI prefab approval");
		auto asset = commands.execute(create);
		check(!asset.at("id").get<std::string>().empty() && fs::exists(path) && fs::exists(path + ".meta"),
			"Ember failed to create UI prefab");
		check(refuses("create_ui_prefab", {{"node", button}, {"path", path}}), "UI prefab overwrote an asset");
		commands.execute(command("delete_node", {{"node", canvas}}));
		puts("Verified Ember UI presets, component editing, stylesheets and prefab creation");
	}
	auto newText = command("create_text", {{"path", "Assets/Tests/Blank.txt"}});
	check(!newText.approval.empty(), "Missing text creation approval");
	commands.execute(newText);
	check(fs::file_size("Assets/Tests/Blank.txt") == 0, "New text file was not empty");
	commands.execute(command("delete_asset", {{"path", "Assets/Tests/Blank.txt"}}));
	check(!fs::exists("Assets/Tests/Blank.txt.meta"), "Deleted TXT left metadata behind");
	GameFiles::Write("External.txt", literal);
	commands.execute(command("import_asset", {{"source", Projects::Utf8(fs::absolute("External.txt"))}, {"path", "Assets/Tests/Imported.txt"}}));
	app.fileSystem->DragAndDrop(Projects::Utf8(fs::absolute("External.txt")));
	check(GameFiles::Read("Assets/Tests/Imported.txt") == literal &&
			GameFiles::Read(destination->path + "/External.txt") == literal,
		"TXT external import failed");
	printf("TXT imports, permissions, literal text, create, edit, save, rename and delete passed\n");
	const std::string jsonPath = "Assets/Tests/Settings.JSON";
	auto& jsonFile = vault.Store("Settings.JSON", "{\"unfinished\":");
	chatSession.Transfer(jsonFile.id, jsonPath);
	auto invalidJson = run("read_code", {{"path", jsonPath}});
	check(!invalidJson.at("valid").get<bool>() && invalidJson.at("error").get<std::string>().contains("column"),
		"JSON import did not expose a syntax error");
	auto editJson = [&](const J& doc, const std::string& text)
	{
		return run("edit_code", {{"path", jsonPath}, {"revision", doc.at("revision")}, {"text", text}});
	};
	check(editJson(invalidJson, "[1,]").at("valid") == false, "Ember accepted a trailing comma");
	auto saveJson = command("save_code", {{"path", jsonPath}});
	saveJson.approval = commands.review(saveJson);
	check(saveJson.approval.contains("Invalid JSON"), "Missing invalid JSON warning");
	bool blocked = false;
	try
	{
		commands.execute(saveJson);
	}
	catch (const std::exception&)
	{
		blocked = true;
	}
	check(blocked && GameFiles::Read(jsonPath) == "{\"unfinished\":", "Unapproved invalid save reached disk");
	saveJson.state = Ember::Step::Approved;
	commands.execute(saveJson);
	check(GameFiles::Read(jsonPath) == "[1,]", "Approved JSON draft did not save");
	check(editJson(run("read_code", {{"path", jsonPath}}), "[1]").at("valid") == true, "JSON repair failed");
	saveJson.approval = commands.review(saveJson);
	commands.execute(saveJson);
	const std::string target = "Assets/Tests/Options.JSON";
	commands.execute(command("move_asset", {{"path", jsonPath}, {"to", target}}));
	check(vault.Path(jsonFile) == target && GameFiles::Read(target) == "[1]", "JSON link or repair lost on move");
	auto createJson = command("create_json", {{"path", "Assets/Tests/New.json"}});
	createJson.approval = commands.review(createJson);
	createJson.state = Ember::Step::Approved;
	commands.execute(createJson);
	check(J::parse(GameFiles::Read("Assets/Tests/New.json")) == J::object(), "Missing default JSON object");
	GameFiles::Write("External.json", "false");
	commands.execute(command("import_asset", {{"source", Projects::Utf8(fs::absolute("External.json"))}, {"path", "Assets/Tests/Imported.json"}}));
	app.fileSystem->DragAndDrop(Projects::Utf8(fs::absolute("External.json")));
	check(GameFiles::Read("Assets/Tests/Imported.json") == "false" &&
			GameFiles::Read(destination->path + "/External.json") == "false",
		"JSON external import failed");
	printf("JSON import, validation, approval, repair, move and creation passed\n");
	if (std::filesystem::exists("cube.fbx"))
	{
		auto& cube = vault.Attach("cube.fbx");
		auto preview = Ember::MeshPreview(vault.Path(cube)).Render(120);
		check(!preview.Png().empty() && !std::filesystem::exists("Assets/cube.fbx"), "Vault model registered without import.");
		previous = vault.Path(cube);
		chatSession.Transfer(cube.id, "Assets/Tests/FromVault.fbx");
		check(!fs::exists(previous) && vault.Path(cube) == "Assets/Tests/FromVault.fbx", "FBX transfer failed.");
	}
	auto& turn = chatSession.Current().turns.emplace_back();
	turn.messages = {"Sample", "Generated test files"};
	chatSession.Deliver(chatSession.Current(), turn, "example.txt", "Example");
	chatSession.Deliver(chatSession.Current(), turn, "image.png", image.Png());
	editor.ember->enabled = true;
	editor.ember->browser.visible = true;
	printf("Ember Vault imports, failure preservation, Library references and previews passed\n");
	printf("Ember window, scene, asset, script and permission checks passed\n");
	check(ImGui::GetLabelIcon("Docs") != ImTextureID_Invalid, "Missing Docs icon");
	auto& manual = editor.docs->manual;
	check(editor.ember->chatSession.manual == &manual && !editor.docs->enabled, "Manual must work while hidden");
	{
		Ember::Conversation chat;
		auto& turn = chat.turns.emplace_back();
		turn.messages.user = "Surprise me";
		turn.requests = 2;
		auto& task = chat.task.emplace();
		task.title = "Tabletop model";
		task.items = {{"Design a rotating orrery", "working"}, {"Handle keyboard input", "pending"}};
		Ember::ReferenceCache cache;
		Ember::Request orbit;
		cache.Append(orbit, chat, &manual, commands, Ember::Access::Code, 5000);
		check(orbit.input.contains("Void RotateAround(") && orbit.input.contains("Single DeltaTime") &&
			!turn.docs.empty() && !editor.docs->enabled, "Missing objective-specific API references");
		task.items.front().status = "done";
		task.items.back().status = "working";
		Ember::Request input;
		cache.Append(input, chat, &manual, commands, Ember::Access::Code, 5000);
		check(input.input.contains("Boolean GetKeyDown(") && !input.input.contains("Void RotateAround("),
			"Ember did not refresh the working objective");
		Ember::Request restricted;
		cache.Append(restricted, chat, &manual, commands, 0, 5000);
		check(!restricted.input.contains("Boolean GetKeyDown("), "Cached C# signatures bypassed Code permissions");
	}
	auto hits = manual.Search("Input.GetKeyDown");
	check(!hits.empty() && hits.front().target == "API/Input.md#getkeydown", "Wrong API search result");
	check(manual.Resolve("Editor/Game.md", "../API/Input.md#getkeydown") == hits.front().target,
		"Broken Docs link");
	check(manual.Help("Code Editor", "GetKeyDown") == hits.front().target &&
			manual.Help("Audio Mixer") == "Editor/Audio-Mixer.md" &&
			manual.Help("Animation") == "Editor/Animation.md" &&
			manual.Help("Animator") == "Editor/Animator.md" &&
			manual.Help("Timeline") == "Editor/Timeline.md" &&
			manual.Help("Code Editor", "Animator.CrossFade") == "API/Animator.md#crossfade" &&
			manual.Help("Code Editor", "Music.Play") == "API/Music.md#play" &&
			manual.Help("Code Editor", "AudioSource.PlayOneShot") == "API/AudioSource.md#playoneshot" &&
			manual.Help("Inspector") == "Editor/Inspector.md",
		"Context help failed");
	std::vector<std::string> sources;
	auto context = manual.Context("How do I use Input.GetKeyDown?", sources, true);
	check(context.contains("GetKeyDown(Key key)") && context.size() < 3400 && sources.size() <= 3,
		"Missing or excessive Docs context");
	sources.clear();
	context = manual.Context("Input GetKey GetMouseButton", sources, false);
	check(context.contains("GetKey(") && context.contains("GetMouseButton(") && sources.size() <= 3,
		"Long Docs queries should return partial matches");
	sources.clear();
	check(manual.Context("zzqx vvkw", sources, false).empty() && sources.empty(), "Unrelated Docs query returned results");
	check(manual.Help("Code Editor", "Lightsteam.Texture.Find(string)") == "API/Texture.md#find",
		"Ambiguous C# method resolved to the wrong class");
	check(manual.Help("Code Editor", "WorldTime.Scale") == "API/WorldTime.md#scale" &&
			manual.Help("Code Editor", "GameTime.Elapsed") == "API/GameTime.md#elapsed" &&
			manual.Help("Code Editor", "Behaviour.WorldUpdate") == "API/Behaviour.md#worldupdate", "Clock API help");
	check(manual.Help("Code Editor", "MeshRenderer.SharedMaterial") == "API/MeshRenderer.md#sharedmaterial" &&
			manual.Help("Code Editor", "Material.SetColor") == "API/Material.md#setcolor" &&
			manual.Help("Code Editor", "Shader.SetGlobalFloat") == "API/Shader.md#setglobalfloat" &&
			manual.Help("Code Editor", "Light.SpotAngle") == "API/Light.md#spotangle" &&
			manual.Help("Code Editor", "RenderSettings.AmbientLight") == "API/RenderSettings.md#ambientlight",
		"Rendering API help is missing or points to the wrong class");
	hits = manual.Search("MeshRenderer.SharedMaterial");
	check(!hits.empty() && hits.front().target == "API/MeshRenderer.md#sharedmaterial", "Wrong shared material search result");
	ImGui::SetWindowFocus("Inspector");
	ImGui::GetIO().AddKeyEvent(ImGuiKey_F1, true);
}
