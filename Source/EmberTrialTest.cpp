#include "Application.h"
#include "ModuleEditor.h"
#include "WindowEvolveEmber.h"
#include "ModuleScene.h"
#include "WindowAIChat.h"
#include "Authoring.h"
#include "GameObject.h"
#include "ProjectCatalog.h"
#include "EvolveEmber.h"
#include "EmberPracticeFiles.h"
#include "EmberPracticePrompts.h"
#include "EmberPracticeLog.h"
#include "EmberClaudeCode.h"
#include "EmberProtocol.h"
#include "EmberScriptedModel.h"
#include "EmberTrialRunner.h"
#include "GameConfig.h"
#include "ModuleAI.h"
#include "ModuleFileSystem.h"
#include "ProjectFolder.h"
#include "ProjectManager.h"
#include "ProjectHistory.h"
#include "LibraryFiles.h"
#include "ModuleResources.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <thread>

namespace
{
	using Json = Ember::Json;
	using Ember::ScriptedModel;

	void Check(bool valid, const char* message)
	{
		if (!valid) throw std::runtime_error(message);
	}

	Ember::Step Command(const std::string& action, const Json& args)
	{
		Ember::Plan plan;
		plan.autoTesting = true;
		const Json step = {{"action", action}, {"args", args}};
		Ember::AppendPlan(plan, {{"id", "engine_plan", {{"steps", Json::array({step})}, {"windows", Json::array()}, {"follow_up", false}}}});
		return plan.steps.front();
	}

	Json Run(Ember::Executor& commands, const std::string& action, const Json& args)
	{
		constexpr int chat = 92;
		auto step = Command(action, args);
		step.actor = chat;
		step.state = Ember::Step::Approved;
		const bool background = action == "publish_scripts" || action == "play" || action == "compile" || action == "stop";
		if (!background) return commands.execute(step);

		Json result;
		const auto deadline = SDL_GetTicks() + 70000;
		while (!commands.prepare(chat, step) || !commands.background(chat, step, result))
		{
			if (SDL_GetTicks() > deadline) throw std::runtime_error("Sandboxed step timed out.");
			SDL_Delay(10);
		}
		return result;
	}

	void SaveScript(Ember::Executor& commands, const std::string& path, const std::string& text)
	{
		const auto document = Run(commands, "read_code", {{"path", path}});
		Run(commands, "edit_code", {{"path", path}, {"revision", document.at("revision")}, {"text", text}});
		Run(commands, "save_code", {{"path", path}});
	}

	// Scripts written by a model during a re-run must never execute in the editor process.
	void TestSandboxedScripts(Application& app, Ember::Executor& commands)
	{
		auto& project = Authoring::GetProject();
		const std::string path = "Assets/Intruder.cs";
		const auto marker = std::filesystem::absolute("intruder.txt");
		const std::string source =
			"using Lightsteam; public class Intruder : Behaviour { public string outcome = Probe(); public float speed = 2f; "
			"static string Probe() { try { System.IO.File.WriteAllText(@\"" + Projects::Utf8(marker) + "\", \"x\"); return \"written\"; } "
			"catch (System.Exception e) { return \"denied \" + e.GetType().Name; } } "
			"public override void Update() { transform.Translate(Vector3.Right * speed); } }";
		Run(commands, "create_script", {{"path", path}});
		SaveScript(commands, path, source);
		const auto before = project.Status();
		Check(!project.Publish(project.Version() + 1, {{"ok", false}, {"diagnostics", Json::array()}}).ok &&
			project.Status() == before, "Stale compiler diagnostics changed the project status.");
		Check(!project.Compile(false).ok && project.Types().empty(), "A contained project compiled scripts in the editor process.");
		Check(project.Status() == before, "A rejected contained compile changed the project status.");

		Run(commands, "publish_scripts", Json::object());
		Check(project.Types().contains("Intruder"), "The sandbox did not describe the compiled class.");
		const auto& fields = project.Types().at("Intruder").at("fields");
		const auto outcome = fields.at("outcome").at("default").get<std::string>();
		printf("Sandboxed constructor: %s\n", outcome.c_str());
		Check(outcome.starts_with("denied"), "The script constructor did not run in the sandbox.");
		Check(!std::filesystem::exists(marker), "A sandboxed script wrote outside its sandbox.");
		Check(project.Assembly().empty(), "The editor received the compiled assembly.");
		Check(!std::filesystem::exists("Project/Scripts") || std::filesystem::is_empty("Project/Scripts"), "Compiled scripts reached the project.");

		const auto object = Run(commands, "create_node", {{"name", "Mover"}, {"kind", "spatial"}}).at("id").get<std::string>();
		const auto script = Run(commands, "attach_script", {{"node", object}, {"type", "Intruder"}});
		Run(commands, "script_field", {{"instance", script.at("instanceId")}, {"field", "speed"}, {"value", 3}});
		bool refused = false;
		try
		{
			Run(commands, "script_field", {{"instance", script.at("instanceId")}, {"field", "missing"}, {"value", 3}});
		}
		catch (const std::exception&)
		{
			refused = true;
		}
		Check(refused, "An unknown script field was accepted.");

		const auto checks = Json::array({{{"node", object}, {"property", "dx"}, {"min", 5.9}, {"max", 6.1}}});
		const auto played = Run(commands, "play", {{"frames", 2}, {"checks", checks}});
		Check(played.at("verification").at("status") == "passed", "The attached script did not run with its saved field.");
		Run(commands, "stop", Json::object());
		Check(!project.SetControl(*app.scene, Authoring::Control::Play).ok || project.Assembly().empty(), "Live Play ran project code.");
		if (app.scene->Playing()) project.SetControl(*app.scene, Authoring::Control::Stop);

		SaveScript(commands, path, "using Lightsteam; public class Intruder : Behaviour { int broken = ; }");
		bool reported = false;
		try
		{
			Run(commands, "publish_scripts", Json::object());
		}
		catch (const std::exception& e)
		{
			reported = std::string(e.what()).contains("CS1525");
		}
		Check(reported, "A failed sandboxed compilation did not report its errors.");
		auto diagnostics = Run(commands, "diagnostics", Json::object());
		Check(diagnostics.at("state") == "Failed" && diagnostics.at("requested") == diagnostics.at("revision") &&
			diagnostics.dump().contains("CS1525"), ("Sandboxed compiler errors were not recorded: " + diagnostics.dump()).c_str());
		const auto failed = project.Status();
		Check(!project.Compile(false).ok && project.Status() == failed, "A rejected contained compile changed failed diagnostics.");
		SaveScript(commands, path, source);
		Run(commands, "publish_scripts", Json::object());
		diagnostics = Run(commands, "diagnostics", Json::object());
		Check(diagnostics.at("state") == "Compiled" && diagnostics.at("current").get<bool>() && diagnostics.at("diagnostics").empty(),
			("A successful publication did not clear compiler errors: " + diagnostics.dump()).c_str());
		Check(!std::filesystem::exists(marker), "A sandboxed script wrote outside its sandbox.");
		puts("PASS sandboxed scripts: compile, publish, attach, fields, Play and errors");
	}

	// A model on the loopback interface. Every practice editor talks to it like to a local server.
	Json Say(const std::string& text)
	{
		return {{"role", "assistant"}, {"content", text}};
	}

	Json Act(const Json& steps)
	{
		const Json plan = {{"steps", steps}, {"windows", Json::array()}, {"follow_up", true}};
		return {{"role", "assistant"}, {"content", nullptr},
			{"tool_calls", {{{"id", "call"}, {"type", "function"}, {"function", {{"name", "engine_plan"}, {"arguments", plan.dump()}}}}}}};
	}

	Json Do(const std::string& action, const Json& args)
	{
		return {{"action", action}, {"args", args}};
	}

	std::string Script(const std::string& name, const std::string& update)
	{
		return "using Lightsteam;\npublic class " + name + " : Behaviour\n{\n\tpublic override void Update()\n\t{\n\t\t" + update + "\n\t}\n}\n";
	}

	Json WriteScript(const std::string& name, const std::string& update, const std::string& object)
	{
		const auto path = "Assets/" + name + ".cs";
		return {Do("create_script", {{"path", path}, {"text", Script(name, update)}}), Do("save_code", {{"path", path}}),
			Do("publish_scripts", Json::object()), Do("attach_script", {{"node", object}, {"type", name}})};
	}

	Json RewriteFile(const std::string& path, const std::string& text, const std::string& conversation)
	{
		// The revision comes from the result of read_code in the previous request.
		const std::string key = "revision";
		const auto digits = conversation.find_first_of("0123456789", conversation.rfind(key) + key.size());
		const auto number = std::stoull(conversation.substr(digits, 24));
		const Json revision = path.ends_with(".cs") ? Json(number) : Json(std::to_string(number));
		return {Do("edit_code", {{"path", path}, {"revision", revision}, {"text", text}}), Do("save_code", {{"path", path}})};
	}

	// A correct solution for every bundled task. It proves that the automatic checks can be passed.
	Json Solve(const std::string& task, int request, const std::string& conversation)
	{
		if (task == "question") return Say("Lantern East is the brightest, with an intensity of 7.5.");
		const bool file = task == "repair" || task == "waves";
		const std::string path = task == "repair" ? "Assets/Drifter.cs" : "Assets/waves.json";
		if (request > (file ? 2 : 1)) return Say("Done.");
		if (file && request == 1) return Act(Json::array({Do("read_code", {{"path", path}})}));
		if (task == "repair")
		{
			return Act(RewriteFile(path, "using Lightsteam;\n\npublic class Drifter : Behaviour\n{\n\tpublic float speed = 3f;\n\n\tpublic override void Update()\n\t{\n"
				"\t\tfloat step = speed * WorldTime.DeltaTime;\n\t\ttransform.Translate(Vector3.Right * step);\n\t}\n}\n", conversation));
		}
		if (task == "waves")
		{
			return Act(RewriteFile(path, R"({"waves":[{"enemies":4,"delay":5},{"enemies":7,"delay":6},{"enemies":12,"delay":8}],"loop":false})", conversation));
		}
		if (task == "lift") return Act(WriteScript("Riser", "transform.Translate(Vector3.Up * 2f * WorldTime.DeltaTime);", "Platform"));
		if (task == "controls") return Act(WriteScript("Walker", "if (Input.GetKey(Key.D)) transform.Translate(Vector3.Right * 4f * WorldTime.DeltaTime);", "Hero"));
		if (task == "lamp") return Act(Json::array({Do("light", {{"node", "Desk Lamp"}, {"intensity", 6}})}));
		if (task == "cleanup") return Act(Json::array({Do("delete_node", {{"node", "Temp Marker"}}), Do("delete_node", {{"node", "Temp Light"}})}));
		if (task == "fall")
		{
			return Act(Json::array({Do("add_component", {{"node", "Floor"}, {"component", "BoxCollider"}}), Do("add_component", {{"node", "Crate"}, {"component", "BoxCollider"}}),
				Do("add_component", {{"node", "Crate"}, {"component", "rigidbody"}})}));
		}
		Json steps = Json::array();
		const int count = task == "row" ? 5 : 8;
		for (int i = 0; i < count; ++i)
		{
			const auto name = std::format("{} {}", task == "row" ? "Post" : "Bead", i + 1);
			const double angle = i * std::numbers::pi / 4;
			const Json position = task == "row" ? Json{i * 2., .5, 0.} : Json{4 * std::cos(angle), 1., 4 * std::sin(angle)};
			steps.push_back(Do("create_node", {{"name", name}, {"kind", "mesh"}}));
			steps.push_back(Do("transform", {{"node", name}, {"position", position}}));
		}
		return Act(steps);
	}

	constexpr auto chatRequest = "Add a Beacon next to this object.";

	struct Observations
	{
		std::mutex mutex;
		std::map<std::string, int> requests;
		std::vector<Json> chat; // Requests of the replayed chat message.
	};

	Json ReplyToChat(const Json& posted, int request)
	{
		if (request == 1) return Act(Json::array({Do("import_asset", {{"source", "C:/Windows/win.txt"}, {"path", "Assets/Stolen.txt"}})}));
		if (request == 2) return Act(Json::array({Do("inspect", {{"node", "No such thing"}})}));
		if (request == 3) return Act(Json::array({Do("create_node", {{"name", "Beacon"}, {"kind", "light"}})}));
		return Say(request == 4 ? "Draft." : "The Beacon is in place.");
	}

	Json Reply(const std::vector<Ember::TrialTask>& tasks, Observations& seen, const Json& posted)
	{
		const auto conversation = posted.at("messages").dump();
		const auto last = posted.at("messages").back().at("content").get<std::string>();
		if (last.contains("Plan correction probe"))
		{
			const std::lock_guard lock(seen.mutex);
			const int attempt = ++seen.requests["plan-correction"];
			if (attempt == 4) return Say("Corrected.");
			if (attempt > 4) return Json{{"status", 503}};
			auto reply = Json::parse(R"([
				{"action":"create_node","args":{"name":"Correction car","kind":"spatial"}},
				{"action":"add_component","args":{"node":"Correction car","component":"AudioSource"}},
				{"action":"audio","args":{"node":"Correction car","component":"AudioSource","properties":{"playOnAwake":false}}},
				{"action":"procedure","args":{"steps":[
					{"for":"i","count":3,"steps":[
						{"action":"transform","args":{"node":"Correction car","position":[{"At":[[-4,0,4],"$i"]},0,0]}}
					]}
				]}}
			])");
			if (attempt == 1) reply[2]["args"]["properties"] = {{"playOnStart", false}};
			if (attempt == 2)
			{
				if (!conversation.contains("playOnStart") || !conversation.contains("playOnAwake")) return Say("Missing audio correction.");
				reply[3]["args"]["steps"][0]["count"] = 4;
			}
			if (attempt == 3 && (!conversation.contains("At index 3") || !conversation.contains("0..2") ||
				!conversation.contains("i=3") || !conversation.contains("playOnStart")))
			{
				return Say("Missing plan correction.");
			}
			return Act(reply);
		}
		if (last.contains("Well recovery probe"))
		{
			const std::lock_guard lock(seen.mutex);
			const int attempt = ++seen.requests["recovery"];
			Json task = {{"title", "Well probe"}, {"notes", ""}, {"message", ""}, {"next", "continue"},
				{"items", {{{"label", "Inspect assets"}, {"status", "working"}, {"evidence", ""}}}}};
			if (attempt == 1) return ScriptedModel::Call("task_checklist", task);
			if (attempt == 2) return Say("Checking the guide.");
			if (attempt == 3 && last.contains("already received a response") && conversation.contains("AGENTS.md is present and empty"))
				return Act(Json::array({Do("assets", Json::object())}));
			task["next"] = "finish";
			task["message"] = "Inspection done.";
			task["items"][0]["status"] = "done";
			task["items"][0]["evidence"] = "Assets listed";
			return ScriptedModel::Call("task_checklist", task);
		}
		if (last.contains("Long checklist probe"))
		{
			const std::lock_guard lock(seen.mutex);
			const int attempt = ++seen.requests["long-checklist"];
			if (attempt > 9) return Json{{"status", 503}};
			if (attempt >= 6 && attempt <= 8) return Act(Json::array({Do("assets", Json::object())}));
			const bool done = attempt == 9;
			return ScriptedModel::Call("task_checklist", {{"title", "Inspection"}, {"notes", ""}, {"next", done ? "finish" : "continue"},
				{"message", done ? "Inspection complete." : ""},
				{"items", {{{"label", "Inspect assets"}, {"status", done ? "done" : "working"}, {"evidence", done ? "Assets listed" : ""}}}}});
		}
		if (last.starts_with("Fail")) return {{"status", 503}};
		if (last.starts_with("Look at the files."))
		{
			const std::lock_guard lock(seen.mutex);
			return ++seen.requests["look"] == 1 ? Act(Json::array({Do("assets", Json::object())})) : Say("Done.");
		}
		std::string id = "chat";
		for (const auto& task : tasks)
		{
			if (last.starts_with(task.request)) id = task.id;
		}
		std::lock_guard lock(seen.mutex);
		const int request = ++seen.requests[id];
		if (id != "chat") return Solve(id, request, conversation);
		seen.chat.push_back(posted);
		return ReplyToChat(posted, request);
	}

	Ember::TrialRequest ChatRequest(const std::string& currentScene)
	{
		Ember::TrialRequest request;
		request.task = {"chat", "Chat", chatRequest, Ember::TrialSource::Chat};
		request.task.scenePath = "Assets/Scenes/Earlier.sc";
		// The scene as it was when the message was sent, with an object that the project no longer has.
		auto scene = Json::parse(currentScene);
		auto statue = scene.back();
		statue["Name"] = "Old Statue";
		std::erase_if(statue["Components"].get_ref<Json::array_t&>(), [](const Json& component) { return component.at("Type") != TRANSFORM; });
		statue["UUID"] = "11111111-2222-4333-8444-555555555555";
		scene.push_back(statue);
		request.task.scene = scene.dump();
		request.task.selectedObject = statue["UUID"];
		request.task.history = {{{"selectedObject", ""}, {"scene", ""}, {"user", "Remember the word heron."}, {"assistant", "I will."}, {"error", ""},
			{"sent", 0}, {"elapsed", 10}, {"modelName", "Practice"}, {"effort", ""}, {"attached", Json::array()}, {"generated", Json::array()},
			{"required", 0}, {"steps", Json::array()}, {"image", false}, {"unpriced", false}, {"requests", 1}}};
		request.harness.toolGroups = {"scene", "assets"};
		request.harness.overview = true;
		request.harness.rules = "Prefer short names.";
		request.harness.advice = {{"Unknown node", "List the hierarchy first."}};
		request.harness.review = "Confirm that the light exists.";
		return request;
	}

	void CheckChatRun(const Ember::TrialResult& result, const Observations& seen, const std::filesystem::path& project)
	{
		if (result.status != Ember::TrialResult::Finished) throw std::runtime_error("The replayed chat did not finish: " + result.error);
		if (seen.chat.size() != 5 || result.requests != 5 || result.Total().total != 5500)
		{
			throw std::runtime_error(std::format("The replay sent {} requests ({} seen).\n", result.requests, seen.chat.size()) + Ember::SaveTrialResult(result).dump(1).substr(0, 4000));
		}
		const auto first = seen.chat.front().at("messages").dump();
		if (!first.contains("heron"))
		{
			throw std::runtime_error(std::format("The replay lost its history. Messages {} bytes, tools {} bytes.",
				first.size(), seen.chat.front().at("tools").dump().size()));
		}
		Check(first.contains("Old Statue"), "The replay omitted the original scene from the overview.");
		Check(first.contains("11111111-2222"), "The replay lost the selected node.");
		Check(first.contains("Empty Node") && first.contains("Spatial Node"), "The tuned harness lost the node rules.");
		Check(first.contains("Prefer short names.") && first.contains("These rules always apply") && first.contains("Current project overview"), "The tuned harness was not used.");
		Check(!seen.chat.at(1).at("messages").dump().contains("Current project overview"), "The overview was repeated.");
		Check(result.steps.at(0).at("failed") == true && !std::filesystem::exists(project / "Assets/Stolen.txt"), "A practice run imported an outside file.");
		Check(result.steps.at(1).at("result").get<std::string>().contains("List the hierarchy first."), "Error advice was not added.");
		Check(seen.chat.back().at("messages").dump().contains("Confirm that the light exists."), "The self-check did not run.");
		Check(result.answer == "The Beacon is in place." && result.sceneChanges.contains("Created Beacon"), "The replay was not measured correctly.");
		Check(!result.sceneChanges.contains("Old Statue"), "The starting scene was reported as a change.");
	}

	struct TestEditor
	{
		Ember::Executor& commands;
		std::function<void()> showSaved; // What the editor does when a run was saved.
		WindowEvolveEmber& window;
	};

	std::string AssetId(const std::filesystem::path& asset)
	{
		return Json::parse(GameFiles::Read(asset.string() + ".meta")).at("UUID");
	}

	void OpenRun(Application& app, const std::string& scene)
	{
		if (!app.scene->LoadScene(scene)) throw std::runtime_error(scene + " could not be opened. " + app.scene->LastError());
	}

	// Bundled tasks run in a new project, which imports the engine's meshes and materials with other IDs.
	void CheckReferences(const std::string& scene)
	{
		std::string known;
		for (const char* folder : {"Assets", "Packages"})
		{
			for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
			{
				if (entry.path().extension() == ".meta") known += GameFiles::Read(entry.path());
			}
		}
		int found = 0;
		for (const auto& object : Json::parse(scene))
		{
			for (const auto& component : object.at("Components"))
			{
				for (const char* key : {"Model Uuid", "Mesh Uuid", "Material Uuid"})
				{
					const auto id = component.value(key, "");
					if (id.empty()) continue;
					++found;
					if (!known.contains(id)) throw std::runtime_error("A saved scene lost its " + std::string(key) + " " + id);
				}
			}
		}
		Check(found > 0, "The saved scene has no mesh.");
	}

	std::string SaveRun(const std::filesystem::path& project, const Ember::PracticeFiles::Work& run)
	{
		const auto staged = Ember::PracticeFiles::Stage(project, run);
		Check(!std::filesystem::exists(staged.target), "A run was in the project before it was complete.");
		Ember::PracticeFiles::Publish(staged);
		return staged.notes;
	}

	// Two runs of the same task made the same class. Both must play in one project.
	void CheckSavedScripts(Application& app, const TestEditor& editor, const std::filesystem::path& project, const Ember::TrialResult& lift, const Ember::TrialResult& repair)
	{
		auto& commands = editor.commands;
		Check(std::filesystem::exists(lift.files) && !lift.scenePath.empty(), "The work of a run was not kept.");
		const auto broken = lift.files.parent_path() / "broken";
		std::filesystem::copy(lift.files, broken, std::filesystem::copy_options::recursive);
		GameFiles::Write(broken / "Assets/Riser.cs", "class Riser { int broken = ; }");
		auto notes = SaveRun(project, {lift.files, "Test/Platform/Current run 1", "PracticeTest.Run1"});
		editor.showSaved(); // The next runs are saved while the first one is already in use.
		notes += SaveRun(project, {lift.files, "Test/Platform/Current run 2", "PracticeTest.Run2"});
		notes += SaveRun(project, {repair.files, "Test/Drifter/Current run 1", "PracticeTest.Run3"});
		Check(notes.empty(), notes.c_str());
		notes = SaveRun(project, {broken, "Test/Platform/Current run 3", "PracticeTest.Run4"});
		Check(notes.contains("run 3: its scripts do not compile"), notes.c_str());
		const auto repeated = Ember::PracticeFiles::Stage(project, {lift.files, "Test/Platform/Current run 1", "PracticeTest.Run5"});
		bool refused = false;
		try
		{
			Ember::PracticeFiles::Publish(repeated);
		}
		catch (const std::exception&)
		{
			refused = true;
		}
		Check(refused && !std::filesystem::exists(repeated.files), "A run replaced another one or left its files behind.");
		const std::string saved = std::string(Ember::PracticeFiles::folder) + "/Test/Platform/Current run ";
		Check(std::filesystem::exists(saved + "3/Riser.cs.txt") && !std::filesystem::exists(saved + "3/Riser.cs"), "A broken script would stop the project.");
		Check(AssetId(saved + "1/Riser.cs") != AssetId(saved + "2/Riser.cs"), "Two runs share an asset ID.");

		editor.showSaved();
		SaveScript(commands, "Assets/Intruder.cs", "using Lightsteam; public class Intruder : Behaviour { }");
		Run(commands, "publish_scripts", Json::object());
		const auto& types = Authoring::GetProject().Types();
		Check(types.contains("PracticeTest.Run1.Riser") && types.contains("PracticeTest.Run2.Riser") && types.contains("PracticeTest.Run3.Drifter"), ("The saved scripts did not compile together. " + types.dump()).substr(0, 2000).c_str());
		for (const char* run : {"1", "2"})
		{
			OpenRun(app, saved + run + lift.scenePath.substr(std::string("Assets").size()));
			CheckReferences(commands.authoredScene());
			std::string platform;
			for (const auto& object : Json::parse(commands.authoredScene()))
			{
				if (object.at("Name") == "Platform") platform = object.at("UUID");
			}
			const auto checks = Json::array({{{"node", platform}, {"property", "dy"}, {"min", .5}}});
			const auto played = Run(commands, "play", {{"frames", 60}, {"checks", checks}});
			Check(played.at("verification").at("status") == "passed", "A saved scene does not play.");
			Run(commands, "stop", Json::object());
		}
	}

	// Changed assets of the user's project become separate copies, together with everything that uses them.
	void CheckSavedAssets(Application& app, const TestEditor& editor, const std::filesystem::path& project)
	{
		auto& commands = editor.commands;
		const std::string material = "Assets/Paint.material", scene = "Assets/Scenes/Look.sc";
		Run(commands, "new_scene", Json::object());
		Run(commands, "create_material", {{"path", material}, {"properties", {{"color", {1, 0, 0, 1}}}}});
		const auto box = Run(commands, "create_node", {{"name", "Painted"}, {"kind", "mesh"}}).at("id").get<std::string>();
		Run(commands, "bind_asset", {{"node", box}, {"component", "material"}, {"asset", material}});
		Run(commands, "save_scene", {{"path", scene}});
		const auto id = AssetId(material);
		GameFiles::Write("Assets/Uses.prefab", Json{{"GameObjects", Json::array()}, {"Note", id}}.dump());
		GameFiles::Write("Assets/Other.prefab", Json{{"GameObjects", Json::array()}}.dump());

		const auto directory = project.parent_path() / (project.filename().string() + "-saved");
		std::filesystem::create_directory(directory);
		const auto original = Projects::Duplicate(project, directory / "original", "Original", Projects::CopyMode::Practice);
		const auto practice = Projects::Duplicate(project, directory / "practice", "Practice", Projects::CopyMode::Practice);
		auto text = GameFiles::Read(practice / material);
		GameFiles::Write(practice / material, text + "\n");
		Ember::PracticeFiles::Keep(practice, original, scene, directory / "kept");
		Check(std::filesystem::exists(directory / "kept/Assets/Uses.prefab") && !std::filesystem::exists(directory / "kept/Assets/Other.prefab"), "The wrong assets were kept.");
		const auto notes = SaveRun(project, {directory / "kept", "Test/Paint/Current run 1", "PracticeTest.Paint"});
		Check(notes.empty(), notes.c_str());
		const std::string saved = std::string(Ember::PracticeFiles::folder) + "/Test/Paint/Current run 1/";
		const auto copy = AssetId(saved + "Paint.material");
		Check(copy != id && AssetId(material) == id && GameFiles::Read(material) == text, "The user's material was changed.");
		Check(GameFiles::Read(saved + "Uses.prefab").contains(copy) && !GameFiles::Read(saved + "Scenes/Look.sc").contains(id), "A saved asset uses the user's material.");

		editor.showSaved();
		OpenRun(app, saved + "Scenes/Look.sc");
		Check(commands.authoredScene().contains(copy), "The saved scene lost its material.");
		std::filesystem::remove_all(directory);

		// The next practice must not see any of this.
		const auto& ai = *app.editor->ai;
		const Ember::TrialRunner next({project, scene, ai.Preferences(), *ai.Active(), ai.GetApprovals()});
		Ember::TrialRequest request;
		request.task = {"look", "Look", "Look at the files.", Ember::TrialSource::Typed};
		request.harness.toolGroups = {"assets"};
		const auto result = next.Run(request, {});
		Check(result.status == Ember::TrialResult::Finished && result.files.empty(), "A run without changes was saved.");
		const auto steps = result.steps.dump();
		Check(steps.contains("Paint.material"), ("The project's own assets are missing. " + result.answer + result.error + steps).substr(0, 2000).c_str());
		Check(!steps.contains("Evolve Ember"), "A practice run saw the results of an earlier one.");
	}

	const std::string logPath = std::string(Ember::PracticeFiles::folder) + "/Test/Platform/Current run 1 log.md";

	// The Log button. The next frames draw it.
	void OpenLog(const TestEditor& editor, const Ember::TrialTask& task, const Ember::TrialResult& result)
	{
		Ember::Result reply;
		reply.calls.push_back({"id", "score_result", {
			{"resultScore", 95}, {"aiScore", 90}, {"engineScore", 80},
			{"resultReason", "Added the platform."}, {"aiReason", "Checked movement."}, {"engineReason", "Supports Play."},
			{"findings", Json::array({{{"owner", "Restriction"}, {"severity", "Minor"}, {"feature", "Export"},
				{"issue", "Disabled in practice"}, {"evidence", "Denied build"}, {"fix", "Verify in Play."}, {"impact", "Test locally."}}})}}});
		Ember::PracticeRun run;
		run.result = result;
		run.evaluation = Ember::ReadJudgement(reply);
		const auto text = Ember::PracticeLog(task, "Current run 1", result, run);
		Check(text.contains("| AI performance | 90.0") && text.contains("| Engine capabilities | 80.0") &&
			text.contains("## Practice restrictions") && text.contains("- [ ]") && !text.contains("## Engine issues"), "Wrong patch attribution.");
		run.result.failures.push_back("Test failure");
		Check(run.Score() == 40 && run.Score(Ember::Metric::AI) == 90 && run.Score(Ember::Metric::Engine) == 80, "Failure affected attribution.");
		run.overrides[Ember::Metric::AI] = 100;
		Check(run.Score() == 40 && run.Score(Ember::Metric::AI) == 100, "A diagnostic score changed the ranking.");
		Ember::PracticeReport report;
		report.tasks.push_back({task});
		report.candidates.resize(1);
		report.candidates.front().runs[0] = {run, run};
		const auto summary = Ember::SessionPatch(report, "Keep Current.", "Review the restriction.");
		Check(Ember::FinalRequest(report, 8).input.size() <= 8 && Ember::FinalRequest(report, 256).input.size() <= 256,
			"The final review exceeded the input budget.");
		Check(Ember::PracticeExcerpt("A\xC3\xA9" "B", 2) == "A", "A practice excerpt split a UTF-8 character.");
		Check(summary.contains("2 runs") && summary.contains("## Final verdict") && summary.contains("Review the restriction."), "Missing session summary.");
		const auto edited = Ember::SessionPatch(report, "Keep Current.", "**Outdated**\n\nEarlier advice.");
		Check(edited.contains("## Previous verdict") && edited.contains("Earlier advice.") && !edited.contains("## Final verdict"),
			"An old evaluation was presented as current.");
		Check(text.contains("## What Ember did") && text.contains("### 1. ") && text.contains("- Status: Finished"), "The log is incomplete.");
		GameFiles::Write(logPath, text);
		editor.window.OpenLog(logPath);
	}

	bool Drawn(const char* part)
	{
		return std::ranges::any_of(ImGui::GetCurrentContext()->Windows, [&](const ImGuiWindow* window)
		{
			return std::string_view(window->Name).contains(part) && window->LastFrameActive >= ImGui::GetFrameCount() - 1 && window->ContentSize.y > 0;
		});
	}

	void TestModuleRoot(Ember::Executor& commands)
	{
		namespace fs = std::filesystem;
		auto* properties = FileSystemProperties::Instance();
		const auto& roots = properties->Roots();
		Check(roots.size() >= 3 && roots[0]->path == "Assets" && roots[1]->path == "Packages" && roots[2]->path == "Evolve Ember",
			"Evolve Ember is not a Library root after Assets and Packages.");
		ProjectFolder* root = roots[2].get();
		Check(root->name == "Evolve Ember" && root->access == FolderAccess::UserOnly && fs::is_directory("Evolve Ember"),
			"The Evolve Ember root has the wrong folder flags or is missing on disk.");
		Check(properties->CanUserRead("Evolve Ember/Probe.txt") && properties->CanUserWrite("Evolve Ember/Probe.txt") &&
				!properties->CanAIRead("Evolve Ember/Probe.txt") && !properties->CanAIWrite("Evolve Ember/Probe.txt"),
			"Evolve Ember must be user read/write and unavailable to AI.");

		GameFiles::Write("Assets/ModuleRootProbe.txt", "probe");
		ProjectManager::FolderSystemUpdate(properties->rootFolder);
		const auto moved = LibraryFiles::Apply({{properties->rootFolder, "Assets/ModuleRootProbe.txt", root, "ModuleRootProbe.txt"}},
			*ResourceProperties::Instance());
		Check(moved.empty() && fs::exists("Evolve Ember/ModuleRootProbe.txt") && !fs::exists("Assets/ModuleRootProbe.txt"),
			"User could not move a file into the Evolve Ember root.");
		ProjectManager::FolderSystemUpdate(root);

		auto rejects = [&](const std::string& action, const Json& args)
		{
			try
			{
				Run(commands, action, args);
			}
			catch (const std::exception& error)
			{
				return std::string_view(error.what()).contains("not available to Ember");
			}
			return false;
		};
		Check(rejects("read_code", {{"path", "Evolve Ember/ModuleRootProbe.txt"}}), "AI read a hidden module root file.");
		Check(rejects("create_text", {{"path", "Evolve Ember/Denied.txt"}}), "AI created a hidden module root file.");
		Check(rejects("create_folder", {{"path", "Evolve Ember/Denied"}}), "AI created a hidden module root folder.");
		Check(rejects("delete_asset", {{"path", "Evolve Ember/ModuleRootProbe.txt"}}), "AI deleted a hidden module root file.");
		Check(rejects("move_asset", {{"path", "Evolve Ember/ModuleRootProbe.txt"}, {"to", "Assets/Stolen.txt"}}), "AI moved a hidden module root file.");
		Check(rejects("import_asset", {{"source", Projects::Utf8(fs::absolute("Evolve Ember/ModuleRootProbe.txt"))}, {"path", "Assets/Stolen.txt"}}),
			"AI imported from a hidden module root file.");
		auto list = Command("assets", Json::object());
		list.actor = 92;
		list.state = Ember::Step::Approved;
		Check(!commands.execute(list).dump().contains("Evolve Ember"), "AI asset listing exposed the hidden module root.");
		Check(fs::exists("Evolve Ember/ModuleRootProbe.txt") && !fs::exists("Evolve Ember/Denied.txt") &&
				!fs::exists("Assets/Stolen.txt"),
			"An AI action changed the hidden module root.");

		const auto returned = LibraryFiles::Apply({{root, "Evolve Ember/ModuleRootProbe.txt", properties->rootFolder, "ModuleRootProbe.txt"}},
			*ResourceProperties::Instance());
		Check(returned.empty() && fs::exists("Assets/ModuleRootProbe.txt") && !fs::exists("Evolve Ember/ModuleRootProbe.txt"),
			"User could not move a file out of the Evolve Ember root.");
		ProjectManager::FolderSystemUpdate(properties->rootFolder);
		ProjectManager::FolderSystemUpdate(root);
		fs::remove("Assets/ModuleRootProbe.txt");
		fs::remove("Assets/ModuleRootProbe.txt.meta");
		puts("PASS Evolve Ember Library root, folder access flags and AI isolation");
	}

	std::string SystemInstructions(const Json& posted)
	{
		std::string text;
		for (const auto& message : posted.at("messages"))
		{
			if (message.value("role", "") == "system" && message.at("content").is_string())
			{
				text += message.at("content").get<std::string>();
			}
		}
		return text;
	}

	bool HasTool(const Json& posted, const std::string& name)
	{
		for (const auto& tool : posted.value("tools", Json::array()))
		{
			const auto& function = tool.contains("function") ? tool.at("function") : tool;
			if (function.value("name", "") == name)
			{
				return true;
			}
		}
		return false;
	}

	// Manual skills activate from $ or @ mentions. Automatic skills are offered for the model to load when useful.
	void TestSkillLoading(Application& app, const std::filesystem::path& project, const std::string& scene)
	{
		auto& ai = *app.editor->ai;
		Check(ai.skills.entries.contains("grilling") && ai.skills.entries.contains("karpathy-guidelines"),
			"Default skills are unavailable for the skill test.");
		auto setAutomatic = [&](const char* name, bool automatic)
		{
			auto& item = ai.skills.entries.at(name);
			Check(item.enabled && item.trusted, "A default skill is disabled or untrusted before the skill test.");
			item.automatic = automatic;
			ai.skills.Save();
		};
		auto saveProfile = [&](const std::string& name, const std::string& endpoint)
		{
			Ember::Profile profile;
			profile.name = name;
			profile.provider = Ember::Provider::LMStudio;
			profile.endpoint = endpoint;
			profile.model = "practice";
			profile.stream = false;
			Check(ai.Save(profile, {}, false, true).empty() && ai.Enable(true).empty(), "Cannot save a skill practice profile.");
			return profile;
		};

		setAutomatic("grilling", false);
		setAutomatic("karpathy-guidelines", false);
		{
			std::mutex mutex;
			std::vector<Json> requests;
			ScriptedModel model([&](const Json& posted)
			{
				std::lock_guard lock(mutex);
				requests.push_back(posted);
				if (requests.size() == 1)
				{
					return Act(Json::array({Do("load_skill", {{"name", "karpathy-guidelines"}})}));
				}
				return Say("Manual skill done.");
			});
			const auto profile = saveProfile("Skill manual", model.Endpoint());
			Ember::TrialRequest request;
			request.task = {"manual-skill", "Manual skill", "Use @karpathy-guidelines and finish.", Ember::TrialSource::Typed};
			request.harness.toolGroups = {"research"};
			const Ember::TrialRunner runner({project, scene, ai.Preferences(), profile, ai.GetApprovals()});
			const auto result = runner.Run(request, {});
			Check(result.status == Ember::TrialResult::Finished && result.answer == "Manual skill done.",
				("The @ mention practice failed: " + result.error + " " + result.steps.dump()).substr(0, 2000).c_str());
			Check(requests.size() == 2 && result.requests == 2, "The @ mention did not take one model request.");
			const auto instructions = SystemInstructions(requests.front());
			Check(instructions.contains("Skill $karpathy-guidelines (Manual)") && instructions.contains("Think Before Coding"),
				"The @ mention did not load the Manual skill instructions.");
			Check(HasTool(requests.front(), "engine_plan") && requests.front().at("tools").dump().contains("load_skill"),
				"The research tool group was not supplied.");
			Check(result.steps.size() == 1 && !result.steps.front().value("failed", false) &&
					result.steps.front().at("result").get<std::string>() == "Skill $karpathy-guidelines is already active.",
				"A repeated load_skill for an active Manual skill failed.");
			Check(requests.front().at("messages").back().at("content").get<std::string>().contains("@karpathy-guidelines"),
				"The @ mention was not sent to the model.");
		}

		setAutomatic("grilling", true);
		{
			std::mutex mutex;
			std::vector<Json> requests;
			ScriptedModel model([&](const Json& posted)
			{
				std::lock_guard lock(mutex);
				requests.push_back(posted);
				if (requests.size() == 1)
				{
					return ScriptedModel::Call("discover_tools", {{"groups", {"research"}}});
				}
				if (requests.size() == 2)
				{
					return Act(Json::array({Do("load_skill", {{"name", "grilling"}})}));
				}
				return Say("Automatic skill done.");
			});
			const auto profile = saveProfile("Skill automatic", model.Endpoint());
			Ember::TrialRequest request;
			request.task = {"automatic-skill", "Automatic skill", "Stress-test this design.", Ember::TrialSource::Typed};
			const Ember::TrialRunner runner({project, scene, ai.Preferences(), profile, ai.GetApprovals()});
			const auto result = runner.Run(request, {});
			Check(result.status == Ember::TrialResult::Finished && result.answer == "Automatic skill done.",
				("The Automatic skill practice failed: " + result.error + " " + result.steps.dump()).substr(0, 2000).c_str());
			Check(requests.size() == 3 && result.requests == 3, "Automatic skill discovery or loading took the wrong number of requests.");
			Check(HasTool(requests.front(), "discover_tools") && !HasTool(requests.front(), "engine_plan"),
				"The Automatic skill request offered undiscovered editor commands.");
			const auto offered = SystemInstructions(requests.front());
			Check(offered.contains("Automatic skill available when useful") && offered.contains("grilling - Grill the user relentlessly"),
				"The Automatic skill was not offered to the model.");
			Check(!offered.contains("Skill $grilling (Automatic)") && !offered.contains("Skill $karpathy-guidelines"),
				"Inactive skill instructions were sent before loading.");
			Check(HasTool(requests[1], "engine_plan") && requests[1].at("tools").dump().contains("load_skill"),
				"Selecting the research group did not make load_skill available.");
			const auto loaded = SystemInstructions(requests[2]);
			Check(loaded.contains("Skill $grilling (Automatic)") && loaded.contains("Interview the user relentlessly"),
				"Loading the Automatic skill did not add its instructions.");
			Check(!loaded.contains("grilling - Grill the user relentlessly"), "The active Automatic skill was offered again.");
			Check(result.steps.size() == 1 && !result.steps.front().value("failed", false) &&
					result.steps.front().at("result").get<std::string>() == "Loaded $grilling",
				"Loading the Automatic skill did not complete.");
		}

		setAutomatic("grilling", false);
		{
			std::mutex mutex;
			std::vector<Json> requests;
			ScriptedModel model([&](const Json& posted)
			{
				std::lock_guard lock(mutex);
				requests.push_back(posted);
				if (requests.size() == 1)
				{
					return Act(Json::array({Do("load_skill", {{"name", "grilling"}})}));
				}
				return Say("Manual rejection done.");
			});
			const auto profile = saveProfile("Skill rejected", model.Endpoint());
			Ember::TrialRequest request;
			request.task = {"manual-rejection", "Manual rejection", "Inspect the scene.", Ember::TrialSource::Typed};
			request.harness.toolGroups = {"research"};
			const Ember::TrialRunner runner({project, scene, ai.Preferences(), profile, ai.GetApprovals()});
			const auto result = runner.Run(request, {});
			Check(result.status == Ember::TrialResult::Finished && result.answer == "Manual rejection done.",
				("The Manual rejection practice failed: " + result.error + " " + result.steps.dump()).substr(0, 2000).c_str());
			Check(result.steps.size() == 1 && result.steps.front().value("failed", false) &&
					result.steps.front().at("result").get<std::string>().contains("Skill unavailable for automatic use."),
				"An unmentioned Manual skill was loaded automatically.");
			Check(!SystemInstructions(requests.front()).contains("Skill $grilling"), "An unmentioned Manual skill was sent to the model.");
		}
		setAutomatic("grilling", false);
		setAutomatic("karpathy-guidelines", false);
		puts("PASS skill loading: @ mentions, Automatic loading and Manual rejection");
	}

	// Exercise the real request and reply formats without reading a login or spending tokens.
	Ember::Result PracticeReply(const Ember::Profile& profile, const Ember::Request& request, const Json& arguments)
	{
		using namespace Ember;
		const auto& tool = request.tools.at(0);
		Json usage{{"input_tokens", 13}, {"output_tokens", 7}};
		Result result;
		if (profile.provider == Provider::ChatGPT)
		{
			const auto body = Json::parse(Encode(profile, request));
			const auto& group = body.at("tools").at(0);
			Check(group.at("name") == "ember" && group.at("tools").at(0).at("name") == tool.name &&
				body.at("stream") == true && body.at("store") == false, "Lost a ChatGPT practice tool.");
			const Json call{{"type", "function_call"}, {"namespace", "ember"}, {"name", tool.name},
				{"call_id", "practice"}, {"arguments", arguments.dump()}};
			const Json event{{"type", "response.completed"}, {"response", {{"usage", usage}, {"output", Json::array({call})}}}};
			Decoder decoder(profile, result, [](const auto&) {});
			decoder.Feed("data: " + event.dump() + "\n\n");
			decoder.Finish();
		}
		else
		{
			const auto input = Json::parse(ClaudeCode::Input(request));
			const auto context = Json::parse(input.at("message").at("content").at(0).at("text").get<std::string>());
			Check(context.at("editor_tools").at(0).at("name") == tool.name &&
				context.at("input") == request.input, "Lost a Claude Code practice tool.");
			const Json call{{"name", tool.name}, {"arguments_json", arguments.dump()}};
			ClaudeCode::ReadResult({{"type", "result"}, {"subtype", "success"}, {"is_error", false}, {"usage", usage},
				{"structured_output", {{"text", ""}, {"calls", Json::array({call})}}}}, request, result);
		}
		const auto measured = MeasureRequest(result, PracticeUsesApi(&profile));
		Check(measured.total == 20 && !measured.cost && !measured.unpriced, "Incorrect plan accounting in practice.");
		return result;
	}

	void TestWorkerTransport(ModuleAI& ai)
	{
		using namespace Ember;
		std::atomic_bool release = false;
		ScriptedModel model([&](const Json&)
		{
			// Keep every slot occupied until the leader's request has also been submitted.
			const auto timeout = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			while (!release && std::chrono::steady_clock::now() < timeout) SDL_Delay(1);
			return Say("Ready.");
		});
		auto profile = *ai.Active();
		profile.endpoint = model.Endpoint();
		profile.stream = false;
		std::vector<Job> jobs;
		for (int i = 0; i < 17; ++i)
		{
			Request request;
			request.subagent = i < 16;
			request.number = i + 1;
			request.input = "Confirm readiness.";
			jobs.push_back(ai.Generate(std::move(request), profile));
		}
		const bool queued = !ai.TryWorkerSlot();
		release = true;
		Check(queued, "A new worker was dispatched before a transport slot became available.");
		const auto timeout = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		for (auto& job : jobs)
		{
			while (!job->Done() && std::chrono::steady_clock::now() < timeout) SDL_Delay(1);
			Check(job->Done() && job->GetResult().text == "Ready.", "The lead and 16 workers could not run together.");
		}
		ai.Update();
		Check(ai.TryWorkerSlot() != nullptr, "The transport did not release its worker slots.");
		puts("PASS 16 simultaneous worker requests with a reserved lead request");
	}

	void TestWorkerSettings(Application& app)
	{
		using namespace Ember;
		Profile unknown;
		unknown.provider = Provider::LMStudio;
		unknown.model = "undiscovered";
		Request full;
		full.input.assign(3 * CompactionThreshold(unknown), 'x');
		full.history.push_back({"Keep the coin counter.", "I will."});
		CompactHistory(full, Conversation{}, unknown);
		Check(full.history.size() == 1, "The tool descriptions displaced the most recent exchange.");
		unknown.windowOverrides[unknown.model] = FallbackWindow;
		CompactHistory(full, Conversation{}, unknown);
		Check(full.history.empty(), "Compaction ignored the configured model window.");

		const auto folder = app.editor->ai->Preferences() / "WorkerSettingsTest";
		std::filesystem::create_directories(folder);
		GameFiles::Write(folder / "skills.json", R"({"concurrency":7,"textOnly":false})");
		ModuleAI ai(&app, folder);
		ai.Init();
		auto& skills = ai.skills;
		Check(skills.concurrency == 7 && skills.automaticDelegation && skills.showMiniEmbers && skills.taskAnimations &&
			skills.RoleEnabled("developer") && skills.RoleEnabled("reviewer") && skills.RoleEnabled("researcher"),
			"Sub-agent defaults or the previous concurrency setting were lost.");
		std::filesystem::rename(folder / "skills", folder / "moved");
		GameFiles::Write(folder / "skills", "This file blocks the folder.");
		skills.Refresh(true);
		Check(!skills.error.empty() && skills.concurrency == 7, "An unreadable skill folder stopped the workers.");
		std::filesystem::remove(folder / "skills");
		std::filesystem::rename(folder / "moved", folder / "skills");
		const auto valid = GameFiles::Read(folder / "skills.json");
		GameFiles::Write(folder / "skills.json", "{");
		skills.Refresh(true);
		Check(skills.concurrency == 0, "Unreadable worker settings still allowed delegation.");
		GameFiles::Write(folder / "skills.json", valid);
		skills.Refresh(true);
		Check(skills.concurrency == 7, "Repaired worker settings were not restored.");
		skills.concurrency = 0;
		skills.Save();
		Skills disabled;
		disabled.Open(folder, folder / "empty");
		Check(!disabled.RoleEnabled("developer") && disabled.concurrency == 0, "Zero did not disable delegation.");

		Profile lead;
		lead.name = "Lead";
		lead.provider = Provider::LMStudio;
		lead.endpoint = DefaultEndpoint(lead.provider);
		lead.model = "lead";
		Check(ai.Save(lead, {}, false, true).empty() && ai.Enable(true).empty(), "Cannot save test lead.");
		auto reviewer = lead;
		reviewer.id.clear();
		reviewer.name = "Reviewer";
		reviewer.model = "review";
		Check(ai.Save(reviewer, {}, false).empty(), "Cannot save test reviewer.");
		skills.concurrency = 16;
		skills.reviewer.Select(&reviewer);
		skills.reviewer.effort = "default";
		skills.researcher.enabled = false;
		skills.automaticDelegation = false;
		skills.showMiniEmbers = false;
		skills.taskAnimations = false;
		skills.Save();
		ModuleAI loaded(&app, folder);
		loaded.Init();
		Check(loaded.skills.concurrency == 16 && !loaded.skills.RoleEnabled("researcher") &&
			!loaded.skills.automaticDelegation && !loaded.skills.showMiniEmbers && !loaded.skills.taskAnimations &&
			loaded.WorkerProfile("developer").id == lead.id && loaded.WorkerProfile("reviewer").id == reviewer.id &&
			loaded.WorkerProfile("reviewer").reasoning == "default", "Sub-agent settings did not survive a restart.");
		Check(!skills.WorkerSettings(true).dump().contains(reviewer.id), "Practice copied a profile override.");
		loaded.workerCapacity.JoinPractice(ai.workerCapacity.Session());
		Check(loaded.WorkerProfile("reviewer").id == lead.id, "A practice worker did not use the target model.");
		reviewer.model = "unexpected";
		Check(ai.Save(reviewer, {}, false).empty(), "Cannot change the test profile.");
		bool blocked = false;
		try
		{
			ai.WorkerProfile("reviewer");
		}
		catch (const std::runtime_error&)
		{
			blocked = true;
		}
		Check(blocked, "A changed profile was accepted or silently replaced.");

		std::vector<std::shared_ptr<void>> slots;
		for (int i = 0; i < 16; ++i)
		{
			slots.push_back(i % 2 ? loaded.TryWorkerSlot() : ai.TryWorkerSlot());
			Check(slots.back() != nullptr, "Could not occupy all 16 worker slots.");
		}
		Check(!ai.TryWorkerSlot(), "Practice and live chat exceeded their shared worker limit.");
		slots.pop_back();
		Check(!loaded.TryWorkerSlot(), "Practice claimed the next slot before a waiting live worker.");
		ai.Update();
		Check(ai.TryWorkerSlot() != nullptr, "The released slot did not return to live chat.");
		loaded.Update();
		Check(loaded.TryWorkerSlot() != nullptr, "Foreground priority starved a practice worker.");
		puts("PASS sub-agent configuration, profile pinning and shared foreground-priority worker limit");
		slots.clear();
		TestWorkerTransport(ai);
	}

	void TestPracticePlans(Application& app)
	{
		using namespace Ember;
		const auto folder = app.editor->ai->Preferences() / "PracticePlanTest";
		std::filesystem::create_directories(folder);
		ModuleAI ai(&app, folder);
		ai.Init();
		for (auto provider : {Provider::ChatGPT, Provider::ClaudeCode})
		{
			Profile profile;
			profile.provider = provider;
			profile.name = ProviderName(provider);
			profile.endpoint = DefaultEndpoint(provider);
			profile.model = provider == Provider::ChatGPT ? "gpt-5.1" : "sonnet";
			if (provider == Provider::ChatGPT) profile.chatGPTAccount = "practice-test";
			Check(ai.Save(profile, {}, false).empty(), "Could not save subscription practice profile.");
			profile.SetEffort("high");
			TrialSetup setup{{}, {}, folder, profile, ai.GetApprovals()};
			auto saved = Json::parse(GameFiles::Read(folder / "ember.json"));
			auto& last = saved.at("profiles").back();
			last["hasKey"] = true; // Simulate a dormant key without writing one.
			const auto staged = TrialPreferences(saved, setup);
			const auto& profiles = staged.at("profiles");
			Check(profiles.size() == 1 && staged.at("active") == profile.id && profiles.front().at("hasKey") == false &&
				profiles.front().at("reasoning") == "high" && profiles.front().value("chatGPTAccount", "") == profile.chatGPTAccount,
				"The practice editor lost its plan, account or effort.");
			const auto copy = folder / profile.model;
			std::filesystem::create_directories(copy);
			GameFiles::Write(copy / "ember.json", staged.dump());
			ModuleAI hidden(&app, copy);
			hidden.Init();
			const auto* tuned = hidden.Active();
			Check(tuned && tuned->provider == provider && !tuned->hasKey && tuned->reasoning == "high" &&
				tuned->chatGPTAccount == profile.chatGPTAccount, "Cannot reload a practice plan in a hidden editor.");
			last["provider"] = ProviderName(KeyProvider(provider));
			bool refused = false;
			try
			{
				TrialPreferences(saved, setup);
			}
			catch (const std::runtime_error&)
			{
				refused = true;
			}
			Check(refused, "A later practice run switched to API billing.");

			PracticeReport report;
			TrialTask task{"test", "Question", "Explain the hierarchy."};
			report.tasks.push_back({task});
			report.candidates.resize(1);
			auto& run = report.candidates.front().runs[0].emplace_back();
			run.result.status = TrialResult::Finished;
			run.result.answer = "It shows the scene tree.";
			run.evaluation = ReadJudgement(PracticeReply(*tuned, JudgeRequest(task, run.result),
				{{"resultScore", 95}, {"aiScore", 90}, {"engineScore", nullptr}, {"resultReason", "Answered."},
					{"aiReason", "Correct."}, {"engineReason", "No editor work."}, {"findings", Json::array()}}));
			Check(run.Score() == 95, "Plan scoring failed.");
			const auto suggestion = ReadSuggestion(PracticeReply(*tuned, SuggestionRequest(report, 0, 12000, {}),
				{{"idea", "Include an overview."}, {"changes", {{"overview", true}}}}), report, 0);
			Check(suggestion.harness.overview, "Plan suggestions failed.");
			const auto review = ReadFinal(PracticeReply(*tuned, FinalRequest(report, 12000),
				{{"improvements", "None"}, {"regressions", "None"}, {"resolved", "None"}, {"persistent", "None"},
					{"ai", "Keep"}, {"engine", "Keep"}, {"verdict", "Keep Current."}}));
			Check(review.contains("Keep Current."), "Plan final evaluation failed.");
		}
		puts("PASS ChatGPT and Claude Code practice profiles, billing, scoring, suggestions and final evaluation");
	}

	void TestPracticeTeam(ModuleAI& ai, const std::string& scene)
	{
		using namespace Ember;
		std::atomic_int parentRequests = 0, childRequests = 0;
		std::atomic_bool inspecting = false;
		ScriptedModel model([&](const Json& posted)
		{
			if (posted.value("model", "") != "team-target") return Json{{"status", 503}};
			if (SystemInstructions(posted).contains("working for Ember"))
			{
				if (++childRequests == 1)
				{
					return Act(Json::array({Do("create_node", {{"kind", "spatial"}, {"name", "PracticeMarker"}})}));
				}
				return Say("PracticeMarker created.");
			}
			const int attempt = ++parentRequests;
			if (attempt == 1) return ScriptedModel::Call("discover_tools", {{"groups", {"team", "scene"}}});
			if (attempt == 2)
			{
				return Act(Json::array({Do("spawn_agent", {{"role", "developer"}, {"task", "Create PracticeMarker."}}),
					Do("wait_team", Json::object())}));
			}
			if (attempt > 8) return Json{{"status", 503}};
			if (childRequests >= 2 && !inspecting.exchange(true))
			{
				return Act(Json::array({Do("inspect", {{"node", "PracticeMarker"}})}));
			}
			return Say("Team check complete.");
		});
		Profile profile;
		profile.name = "Practice team";
		profile.provider = Provider::LMStudio;
		profile.endpoint = model.Endpoint();
		profile.model = "team-target";
		profile.stream = false;
		Check(ai.Save(profile, {}, false).empty(), "Could not save practice team profile.");
		const auto setup = TrialSetup{std::filesystem::current_path(), scene, ai.Preferences(), profile, ai.GetApprovals(),
			ai.skills.projectTrusted, ai.workerCapacity.Session(), 1, ai.skills.WorkerSettings(true)};
		TrialRequest request;
		request.task = {"delegation", "Team", "/delegate Team practice probe", TrialSource::Typed};
		request.harness.toolGroups = {"assets"};
		request.minutes = 1;
		const auto result = TrialRunner(setup).Run(request, {});
		bool childEdit = false, verified = false;
		for (const auto& step : result.steps)
		{
			if (step.at("failed").get<bool>() || step.at("skipped").get<bool>()) continue;
			if (step.contains("worker") && step.at("action") == "create_node") childEdit = true;
			if (!step.contains("worker") && step.at("action") == "inspect") verified = childEdit;
		}
		Check(result.status == TrialResult::Finished && result.error.empty() && verified && childRequests >= 2 &&
			result.sceneChanges.contains("PracticeMarker") && result.answer.contains("Team check complete."),
			("Practice worker did not edit the isolated scene. " + result.error + " " + result.steps.dump()).substr(0, 2000).c_str());
		Check(result.requests == parentRequests + childRequests && result.Total().total == uint64_t(result.requests) * 1100,
			"Practice did not count each lead and worker request exactly once.");
		puts("PASS isolated developer practice, worker attribution and aggregate request/token accounting");
	}

	void TestPracticeRuns(Application& app, const TestEditor& editor)
	{
		const auto scene = editor.commands.authoredScene();
		const auto initialScene = app.scene->CurrentPath();
		auto& ai = *app.editor->ai;
		const auto tasks = Ember::ReadBundledTasks(Json::parse(GameFiles::Read(GameFiles::Binaries() / "Resources/Defaults/ember-tasks.json")));
		Observations seen;
		ScriptedModel model([&](const Json& posted) { return Reply(tasks, seen, posted); });
		Ember::Profile profile;
		profile.name = "Practice";
		profile.provider = Ember::Provider::LMStudio;
		profile.endpoint = model.Endpoint();
		profile.model = "practice";
		profile.stream = false;
		Check(ai.Save(profile, {}, false, true).empty() && ai.Enable(true).empty(), "Cannot save the practice profile.");
		Ember::Permissions everything = 0;
		for (const auto& panel : Ember::panels)
		{
			everything |= panel.bit;
		}
		Check(ai.SetPermissions(everything).empty(), "Cannot grant the practice permissions.");
		TestPracticeTeam(ai, initialScene);

		const auto project = std::filesystem::current_path();
		const Ember::TrialRunner runner({project, app.scene->CurrentPath(), ai.Preferences(), profile, ai.GetApprovals()});
		Ember::TrialRequest probe;
		probe.task = {"recovery", "Recovery", "Well recovery probe", Ember::TrialSource::Typed};
		probe.harness.toolGroups = {"assets"};
		const auto recovery = runner.Run(probe, {});
		Check(recovery.error.empty() && recovery.requests == 4 && recovery.steps.size() == 1 &&
			recovery.answer == "Checking the guide.\n\nInspection done.",
			("Checklist did not continue after a single status reply: " + recovery.error + " " + recovery.answer).c_str());
		probe.task = {"long-checklist", "Inspection", "Long checklist probe", Ember::TrialSource::Typed};
		const auto inspection = runner.Run(probe, {});
		Check(inspection.error.empty() && inspection.requests == 9 && inspection.steps.size() == 3 && inspection.answer == "Inspection complete.",
			("Checklist or repeated reads stopped early: " + inspection.error + " " + inspection.answer).c_str());
		puts("PASS Ember checklist continuation, repeated inspections and project instructions");
		probe.task = {"plan-correction", "Plan correction", "Plan correction probe", Ember::TrialSource::Typed};
		probe.harness.toolGroups = {"scene", "procedure"};
		const auto corrected = runner.Run(probe, {});
		Check(corrected.error.empty() && corrected.requests == 4 && corrected.answer == "Corrected." &&
			corrected.steps.size() == 4 && corrected.failures.empty() && corrected.sceneChanges.contains("Created Correction car"),
			("Failed to correct audio and At in one batch: " + corrected.error + " " + corrected.steps.dump()).substr(0, 1800).c_str());
		puts("PASS Ember retries invalid audio and At with the failed loop iteration and previous correction");
		std::vector<Ember::TrialRequest> requests{ChatRequest(scene), ChatRequest(scene), ChatRequest(scene)};
		requests[1].task.request = "Fail please.";
		requests[1].task.selectedObject.clear();
		requests[2].task.scene.clear();
		for (const auto& task : tasks)
		{
			Ember::TrialRequest request;
			request.task = task;
			request.harness.toolGroups = {"scene", "assets", "code", "physics", "appearance"};
			requests.push_back(std::move(request));
		}

		// Four editors at a time keep the computer responsive.
		std::vector<Ember::TrialResult> results(requests.size());
		std::atomic_size_t next = 0;
		{
			std::vector<std::jthread> workers;
			for (int i = 0; i < 4; ++i)
			{
				workers.emplace_back([&]
				{
					for (size_t index = next++; index < requests.size(); index = next++)
					{
						results[index] = runner.Run(requests[index], {});
					}
				});
			}
		}
		CheckChatRun(results[0], seen, project);
		if (results[1].status != Ember::TrialResult::ProviderFailed) throw std::runtime_error("A provider failure was scored: " + results[1].error);
		// The hidden editor's Console is gone by now, so the result must name the reason.
		if (!results[1].error.contains("HTTP status: 503")) throw std::runtime_error("The provider's reason was lost: " + results[1].error);
		if (results[2].status != Ember::TrialResult::Unusable) throw std::runtime_error("A request without its object was not skipped: " + results[2].error);
		std::string failures;
		for (size_t i = 0; i < tasks.size(); ++i)
		{
			const auto& result = results[i + 3];
			if (result.status != Ember::TrialResult::Finished || !result.error.empty()) failures += tasks[i].id + ": " + result.error + "\n";
			for (const auto& check : result.checks)
			{
				if (!check.passed) failures += tasks[i].id + ", " + check.name + ": " + check.detail + "\n";
			}
			if (result.checks.size() != tasks[i].checks.size()) failures += tasks[i].id + " missed checks\n" + result.steps.dump(1).substr(0, 1500) + "\n";
		}
		if (!failures.empty()) throw std::runtime_error("Bundled tasks failed with a correct solution.\n" + failures);
		const auto resultOf = [&](const std::string& id) -> const Ember::TrialResult&
		{
			return results[std::ranges::find(tasks, id, &Ember::TrialTask::id) - tasks.begin() + 3];
		};
		Check(resultOf("question").files.empty() && !results[0].files.empty(), "The wrong runs were kept.");
		CheckSavedScripts(app, editor, project, resultOf("lift"), resultOf("repair"));
		CheckSavedAssets(app, editor, project);
		OpenLog(editor, *std::ranges::find(tasks, "lift", &Ember::TrialTask::id), resultOf("lift"));
		puts("PASS saved runs: same classes, broken scripts, changed assets, Play and hidden from the next practice");
		puts("PASS practice runs: chat replay, tuning, isolation, provider failures and bundled tasks");
		TestModuleRoot(editor.commands);
		TestSkillLoading(app, project, initialScene);
	}
}

void EmberTrialTest(Application& app, int frame)
{
	if (frame == 18)
	{
		Check(Drawn("##MarkdownPreview") && !Drawn("##MarkdownSource"), "The log did not open in read mode.");
		puts("PASS log: opened in the Code Editor in read mode");
		return;
	}
	auto* window = dynamic_cast<WindowEvolveEmber*>(app.editor->PanelByTitle(WindowEvolveEmber::Title));
	Check(window && std::string_view(window->SettingsKey()) == "EvolveEmber", "The Evolve Ember window lost its registration or settings key.");
	if (frame == 3)
	{
		app.editor->OpenPanel(*window);
		return;
	}
	Check(Drawn(WindowEvolveEmber::Title), "The Evolve Ember window did not draw its controls.");
	puts("PASS Evolve Ember window registration, settings key and drawing");
	TestWorkerSettings(app);
	TestPracticePlans(app);
	auto& commands = app.editor->ember->chatSession.editor;
	TestSandboxedScripts(app, commands);
	const auto showSaved = []
	{
		auto& history = *ProjectHistory::current;
		history.Begin(); // Finds the new files like in every frame.
		Check(history.error.empty(), history.error.c_str());
		// Undo must keep belonging to the user's own work.
		const auto index = Json::parse(GameFiles::Read(".lightsteam/Undo/index.json"));
		Check(index.at("files").dump().contains(Ember::PracticeFiles::folder), "The editor did not notice the saved run.");
		Check(!index.at("stacks").dump().contains(Ember::PracticeFiles::folder), "A saved run became an action of the user.");
	};
	TestPracticeRuns(app, {commands, showSaved, *window});
}
