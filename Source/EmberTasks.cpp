#include "EmberChat.h"
#include <algorithm>
#include <format>
#include <ranges>
#include <utility>

namespace Ember
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		std::string Excerpt(const std::string& value, size_t limit)
		{
			if (value.size() <= limit)
				return value;
			while (limit && (value[limit] & 0xc0) == 0x80)
			{
				--limit;
			}
			return value.substr(0, limit) + "...";
		}

		Json Objectives(const Checklist& task)
		{
			Json list = Json::array();
			for (const Ember::Objective& item : task.items)
			{
				list.push_back({{"label", item.label}, {"status", item.status}, {"evidence", item.evidence}, {"result", item.result},
					{"lastAction", item.lastAction}});
			}
			return list;
		}

		std::string Content(const Json& data, const char* key, size_t limit, bool optional = false, const std::string& path = "task_checklist")
		{
			if (optional && !data.contains(key))
				return {};
			std::string text = RequireField(data, key, "string", path).get<std::string>();
			if ((!optional && text.find_first_not_of(" \t\r\n") == text.npos) || text.size() > limit || text.contains('\0') ||
				SensitiveText(text))
			{
				throw InvalidReply(
					path + "." + key + " expected safe " + (optional ? "" : "nonempty ") + "text up to " + std::to_string(limit) + " bytes.");
			}
			return text;
		}

		void AddProgress(Turn& turn, const std::string& text)
		{
			if (text.empty() || turn.progress == text || turn.progress.ends_with("\n\n" + text))
				return;
			if (!turn.progress.empty())
				turn.progress += "\n\n";
			turn.progress += text;
		}

		// A failed batch has already been removed from the executable queue. Keep only a
		// compact reminder for replanning, never replay old arguments or approvals.
		std::string InterruptedWork(const Conversation& chat, size_t first)
		{
			std::set<std::string> handled;
			std::map<std::string, bool> compiled;
			std::string reminders;
			for (size_t t = chat.turns.size(); t > first; --t)
			{
				const std::vector<Ember::Step>& steps = chat.turns[t - 1].plan.steps;
				size_t batchStart = steps.size();
				for (size_t i = steps.size(); i > 0;)
				{
					const Ember::Step& step = steps[--i];
					if (step.IsObservation() && step.action != "compile" && step.action != "screenshot")
						continue;
					if (step.state != Step::Skipped && step.state != Step::Done && step.state != Step::Failed)
						continue;
					if ((step.action == "save_code" || step.action == "compile" || step.action == "edit_code") && step.state != Step::Skipped &&
						step.args.contains("path"))
					{
						const std::string& path = step.args.at("path").get_ref<const std::string&>();
						// Saving a shader compiles it, and a failed import throws CompilerIssue.
						// A later edit invalidates that evidence even before another save.
						if (Extension(path) == ".shader")
							compiled.try_emplace(path, step.state == Step::Done && step.action != "edit_code");
					}
					Json target = {{"action", step.action}};
					for (const char* key : {"path", "node", "component", "instance", "field", "window", "name"})
					{
						if (step.args.contains(key) && step.args.at(key).is_string())
							target[key] = step.args.at(key);
					}
					if (!handled.insert(target.dump()).second || step.state != Step::Skipped)
						continue;
					// All consecutive skipped steps share the same failure. Find it once per batch.
					if (i < batchStart)
					{
						batchStart = i;
						while (batchStart && steps[batchStart - 1].state == Step::Skipped)
						{
							--batchStart;
						}
					}
					if (!batchStart)
						continue;
					const Ember::Step& failure = steps[batchStart - 1];
					if (failure.state != Step::Failed || failure.decision == "Denied")
						continue;
					if (chat.task && !failure.objective.empty())
					{
						std::vector<Ember::Objective>::const_iterator item =
							std::ranges::find(chat.task->items, failure.objective, &Objective::label);
						if (item == chat.task->items.end() || item->status == "done")
							continue;
						target["objective"] = failure.objective;
					}
					target["skippedAfter"] = failure.action;
					if (failure.args.contains("path"))
					{
						const std::string path = failure.args.at("path").get<std::string>();
						target["dependency"] = path;
						if (compiled.contains(path) && compiled.at(path))
						{
							if (step.action == "compile" && step.args.value("path", "") == path)
								continue;
							target["dependencyCompiled"] = true;
						}
					}
					if (step.args.contains("shader"))
						target["shader"] = step.args.at("shader");
					if (step.args.contains("asset"))
						target["asset"] = step.args.at("asset");
					const std::string row = target.dump();
					if (row.size() > 1024 || SensitiveText(row))
						continue;
					if (reminders.size() + 1 + row.size() > 2048)
						return reminders;
					reminders += "\n" + row;
				}
			}
			return reminders;
		}

		void RequirePlayEvidence(const std::vector<const Step*>& results, const Objective& item, const std::string& path)
		{
			std::vector<const Step*> passed;
			for (const Ember::Step* step : std::views::reverse(results))
			{
				if (step->objective != item.label || !step->ChecksGameplay())
					continue;
				if (step->state == Step::Done)
				{
					passed.push_back(step);
					continue;
				}
				if (step->state != Step::Failed)
					continue;
				if (passed.empty())
				{
					throw InvalidReply(path + " has no passing Play retest. Retry if permitted or mark it blocked.");
				}
				if (!step->checkFailed)
					continue;
				auto repeated = [&](const Step* test)
				{
					return test->args.at("checks") == step->args.at("checks") &&
						test->args.value("frames", 1) == step->args.value("frames", 1) &&
						test->args.value("input", Json::object()) == step->args.value("input", Json::object());
				};
				if (!std::ranges::any_of(passed, repeated))
				{
					throw InvalidReply(path + " needs a passing retest with the same checks, input and frame count.");
				}
			}
		}
	}

	Tool ChecklistTool()
	{
		Json item = {{"type", "object"}, {"required", {"label", "status"}},
			{"properties",
				{{"label", {{"type", "string"}}}, {"status", {{"type", "string"}, {"enum", {"pending", "working", "blocked", "done"}}}},
					{"evidence", {{"type", "string"}}}, {"result", {{"type", "integer"}, {"minimum", 0}}}}}};
		return {"task_checklist",
			"Start automatically for substantial multi-objective requests, including design and research. "
			"Skip for simple requests. Send the full revised list, one working objective at a time. "
			"Split, reorder or reopen as needed. Only mark done with concrete evidence. Ember links the last "
			"successful action of each objective automatically. Explain blocked items in evidence and proceed with "
			"independent items. notes is a compact running summary of decisions, files, findings and remaining issues. "
			"message is a visible milestone, question or final report. Leave it empty for routine steps. continue requests another model call "
			"after any engine_plan. ask waits for user input. finish requires all items done and a report of outcomes, "
			"verification and limitations. Never finish or ask alongside editor operations.",
			{{"type", "object"}, {"required", {"title", "items", "next", "message", "notes"}},
				{"properties",
					{{"title", {{"type", "string"}}}, {"items", {{"type", "array"}, {"items", item}}},
						{"next", {{"type", "string"}, {"enum", {"continue", "ask", "finish"}}}}, {"message", {{"type", "string"}}},
						{"notes", {{"type", "string"}}}}}}};
	}

	void Turn::KeepProgress()
	{
		AddProgress(*this, messages.assistant);
		messages.assistant.clear();
	}

	size_t Checklist::Done() const
	{
		return std::ranges::count(items, "done", &Objective::status);
	}

	uint64_t Checklist::Duration() const
	{
		if (state != Running)
			return elapsedMs;
		return elapsedMs + std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count();
	}

	void Checklist::SetState(State value, std::string message)
	{
		elapsedMs = Duration();
		started = Clock::now();
		state = value;
		reason = std::move(message);
	}

	std::string Checklist::GetTotals() const
	{
		const std::string usage = partial && !tokens ? "tokens unavailable" : TokenCount(tokens) + (partial ? "+ tokens" : " tokens");
		return std::format("{} requests | {} | {}", requests, usage, FormatDuration(Duration() / 1000));
	}

	bool Conversation::Waiting() const
	{
		if (turns.empty())
			return false;
		const Ember::Plan& plan = turns.back().plan;
		return plan.blocked || (Busy() && plan.Pending() && plan.steps[plan.next].state == Step::Waiting) ||
			(task && task->state == Checklist::Waiting);
	}

	Json SaveChecklist(const Checklist& task)
	{
		return {{"title", task.title}, {"notes", task.notes}, {"state", int(task.state)}, {"reason", task.reason}, {"first", task.first},
			{"required", task.required}, {"items", Objectives(task)}, {"requests", task.requests}, {"runRequests", task.runRequests},
			{"tokens", task.tokens}, {"partial", task.partial}, {"elapsed", task.Duration()}, {"sceneBound", task.sceneBound},
			{"scenePath", task.scenePath}, {"collapsed", task.collapsed}, {"queuedSelection", task.queuedSelection}, {"queued", task.queued},
			{"queuedFiles", task.queuedFiles}};
	}

	Checklist ReadChecklist(const Json& data)
	{
		Checklist t;
		t.sceneBound = data.value("sceneBound", false);
		t.scenePath = data.value("scenePath", "");
		t.first = data.at("first");
		t.title = data.at("title");
		t.notes = data.at("notes");
		t.required = data.at("required");
		t.requests = data.at("requests");
		t.runRequests = data.at("runRequests");
		t.tokens = data.at("tokens");
		t.partial = data.at("partial");
		t.elapsedMs = data.at("elapsed");
		t.collapsed = data.at("collapsed");
		t.queued = data.at("queued");
		t.queuedSelection = data.value("queuedSelection", "");
		t.queuedFiles = data.at("queuedFiles").get<FileIds>();
		t.reason = data.at("reason");
		t.state = static_cast<Checklist::State>(data.at("state").get<int>());
		for (const nlohmann::json& row : data.at("items"))
		{
			t.items.push_back({row.at("label"), row.at("status"), row.at("evidence"), row.at("result"), row.value("lastAction", size_t{})});
		}
		if (t.items.empty())
			throw std::runtime_error("Empty saved checklist.");
		return t;
	}

	void ChatSession::UpdateTask(Conversation& chat, const Json& update, bool hasActions)
	{
		Ember::Turn& turn = chat.turns.back();
		Checklist next;
		if (chat.task)
			next = *chat.task;
		else
		{
			next.first = chat.turns.size() - 1;
			next.started = turn.started;
			next.requests = next.runRequests = turn.requests;
			next.tokens = turn.usage.Total().value_or(0);
			next.partial = turn.partial;
		}
		const std::string action = RequireField(update, "next", "string", "task_checklist").get<std::string>();
		const bool more = action == "continue";
		if ((!more && action != "ask" && action != "finish") || (!more && hasActions))
		{
			throw InvalidReply("task_checklist.next expected continue, ask or finish. Only continue allows editor steps.");
		}
		if (editor.scene && !next.sceneBound)
		{
			std::tie(next.generation, next.scenePath) = editor.scene();
			next.sceneBound = true;
		}
		if (!chat.task || update.contains("title"))
			next.title = Content(update, "title", 240);
		if (update.contains("notes"))
			next.notes = Content(update, "notes", 4096, true);
		std::string message = Content(update, "message", 65536, more);
		const nlohmann::json& items = RequireField(update, "items", "array", "task_checklist");
		if (items.empty() || items.size() > 100)
		{
			throw InvalidReply("task_checklist.items expected 1 to 100 objectives.");
		}
		std::vector<const Step*> results;
		for (size_t i = next.first; i < chat.turns.size(); ++i)
		{
			for (Ember::Step& s : chat.turns[i].plan.steps)
			{
				results.push_back(&s);
			}
		}
		next.items.clear();
		for (const nlohmann::json& row : items)
		{
			std::string path = "task_checklist.items[" + std::to_string(next.items.size()) + "]";
			Ember::Objective& item = next.items.emplace_back();
			item.label = Content(row, "label", 320, false, path);
			item.status = RequireField(row, "status", "string", path).get<std::string>();
			const bool done = item.status == "done";
			if (!done && item.status != "blocked" && item.status != "pending" && item.status != "working")
			{
				throw InvalidReply(path + ".status expected pending, working, done or blocked.");
			}
			item.evidence = Content(row, "evidence", 1024, !done && item.status != "blocked", path);
			if (row.contains("result"))
				RequireField(row, "result", "integer", path);
			item.result = row.value("result", size_t{});
			if (chat.task)
			{
				std::vector<Ember::Objective>::iterator old = std::ranges::find(chat.task->items, item.label, &Objective::label);
				if (old != chat.task->items.end())
					item.lastAction = old->lastAction;
			}
			if (done && item.lastAction)
			{
				RequirePlayEvidence(results, item, path);
				if (item.lastAction > results.size())
					throw InvalidReply(path + " has no matching action.");
				const Ember::Step& last = *results[item.lastAction - 1];
				if (last.state != Step::Done || last.objective != item.label)
				{
					throw InvalidReply(path + " needs a successful action for this objective. Retry it or mark it blocked.");
				}
				item.result = item.lastAction;
			}
			if (item.result && (item.result > results.size() || results[item.result - 1]->state != Step::Done))
			{
				throw InvalidReply(path + ".result expected the number of a successful editor result or 0 for non-editor work.");
			}
		}
		if (std::ranges::count(next.items, "working", &Objective::status) > 1)
		{
			throw InvalidReply("task_checklist.items allows only one working objective.");
		}
		if (hasActions && std::ranges::find(next.items, "working", &Objective::status) == next.items.end())
		{
			throw InvalidReply("task_checklist.items must mark one objective working before using engine_plan.");
		}
		if (action == "finish")
		{
			if (next.Done() != items.size())
				throw InvalidReply("task_checklist.next cannot finish while objectives are incomplete.");
			if (chat.task)
			{
				for (Ember::Objective& old : chat.task->items)
				{
					if (old.status != "done" && std::ranges::find(next.items, old.label, &Objective::label) == next.items.end())
					{
						throw InvalidReply("task_checklist.items cannot omit unfinished objectives when finishing.");
					}
				}
			}
		}
		next.required |= turn.plan.required;
		chat.task = std::move(next);
		if (more)
		{
			turn.KeepProgress();
			AddProgress(turn, message);
			if (!message.empty() && chat.task->first + 1 < chat.turns.size() && !turn.messages.user.empty())
				turn.answered = true;
		}
		else
		{
			if (turn.messages.assistant != message)
			{
				turn.KeepProgress();
			}
			turn.messages.assistant = message;
			if (action == "finish")
				Archive(chat, Checklist::Complete);
			else
				chat.task->SetState(Checklist::Waiting, "Waiting for your answer");
		}
	}

	void ChatSession::RecordAction(Conversation& chat, const Step& step)
	{
		if (!chat.task)
			return;
		Ember::Checklist& task = *chat.task;
		std::vector<Ember::Objective>::iterator item = std::ranges::find(task.items, "working", &Objective::status);
		if (item == task.items.end() || item->label != step.objective)
			return;
		// A read can prove a research objective without replacing evidence of an edit or compile.
		const bool read = step.state == Step::Done && step.IsObservation() && step.action != "compile";
		size_t offset = 0;
		for (size_t t = task.first; t < chat.turns.size(); ++t)
		{
			const Ember::Plan& plan = chat.turns[t].plan;
			if (read && item->lastAction > offset && item->lastAction <= offset + plan.steps.size())
			{
				const Ember::Step& previous = plan.steps[item->lastAction - offset - 1];
				if (!previous.IsObservation() || previous.action == "compile")
					return;
			}
			if (t + 1 == chat.turns.size())
			{
				item->lastAction = offset + plan.next + 1;
			}
			offset += plan.steps.size();
		}
		item->result = 0;
		if (step.state == Step::Failed)
		{
			const bool repairable = step.compilationFailed || step.checkFailed;
			if (!repairable || chat.turns.back().plan.failures >= 3)
				item->status = "blocked";
			item->evidence = Excerpt(step.result, 512);
		}
		else if (step.action == chat.turns.back().plan.lastFailure && chat.turns.back().plan.failures > 0)
		{
			item->evidence.clear();
		}
	}

	void ChatSession::Archive(Conversation& chat, Checklist::State state)
	{
		Ember::Turn& turn = chat.turns.back();
		if (!chat.worker)
			PauseTeam(true);
		chat.task->SetState(state);
		turn.archived = std::move(chat.task);
		chat.task.reset();
		chat.access = {};
		turn.plan.once = 0;
		turn.plan.blocked = 0;
		turn.interrupted = false;
		if (vault.Enabled())
			SaveVault();
	}

	void ChatSession::CancelTask()
	{
		dispatchRequested = resumeRequested = false;
		Ember::Conversation& chat = Current();
		if (!chat.task)
			return;
		if (chat.Busy())
			Stop();
		Ember::Checklist& task = *chat.task;
		if (!task.queued.empty())
		{
			chat.draft = task.queued + (chat.draft.empty() ? "" : "\n" + chat.draft);
		}
		for (std::string& id : task.queuedFiles)
		{
			if (!std::ranges::contains(chat.attached, id))
				chat.attached.push_back(id);
		}
		task.queued.clear();
		task.queuedFiles.clear();
		Dismiss();
		Archive(chat, Checklist::Cancelled);
	}

	void ChatSession::Resume()
	{
		Ember::Conversation& chat = Current();
		if (!chat.task || chat.Busy() || Unavailable())
			return;
		if (workingScene.empty())
			TaskTurn(chat, true);
		else
			resumeRequested = true;
	}

	bool ChatSession::CheckTaskScene(Checklist& task)
	{
		if (editor.scene && task.sceneBound)
		{
			std::pair<uint64_t, std::string> generationPair = editor.scene();
			uint64_t& generation = generationPair.first;
			std::string& path = generationPair.second;
			if (generation != task.generation && (path.empty() || path != task.scenePath))
			{
				task.redirect = true;
				task.SetState(Checklist::Paused,
					"Scene changed. Reopen " + (task.scenePath.empty() ? std::string("the original unsaved scene") : task.scenePath) +
						" to resume.");
				return false;
			}
			task.generation = generation;
			task.scenePath = path;
			task.redirect = false;
		}
		return true;
	}

	void ChatSession::TaskTurn(Conversation& chat, bool resume)
	{
		Ember::Checklist& task = *chat.task;
		chat.timer.Stop();
		if (!CheckTaskScene(task))
			return;
		Ember::Turn& prior = chat.turns.back();
		prior.StopResearch();
		if (backgroundActor == chat.id)
			backgroundActor = 0;
		Ember::Plan& plan = prior.plan;
		if (editor.cancelCapture)
			editor.cancelCapture(chat.id);
		if (editor.cancelWork)
			editor.cancelWork(chat.id);
		for (size_t i = plan.next; i < plan.steps.size(); ++i)
		{
			plan.steps[i].state = Step::Skipped;
		}
		plan.next = plan.steps.size();
		plan.blocked = plan.once = 0;
		task.required |= plan.required;
		if (resume)
			task.runRequests = 0;
		if (!ai.RequestsLeft(task.runRequests))
		{
			// Keep steering and attachments queued until Resume can send them.
			task.SetState(Checklist::Paused, "Request limit reached");
			if (vault.Enabled())
				SaveVault();
			return;
		}
		task.SetState(Checklist::Running);
		Ember::Turn& turn = chat.turns.emplace_back();
		turn.plan.autoTesting = chat.turns[chat.turns.size() - 2].plan.autoTesting;
		turn.skills = chat.turns[chat.turns.size() - 2].skills;
		turn.toolGroups = chat.turns[chat.turns.size() - 2].toolGroups;
		turn.excluded = chat.turns[chat.turns.size() - 2].excluded;
		turn.messages.user = std::exchange(task.queued, {});
		turn.selectedObject = std::exchange(task.queuedSelection, {});
		turn.scenePath = task.scenePath;
		turn.attached = std::exchange(task.queuedFiles, {});
		turn.continuation = turn.messages.user.empty() && turn.attached.empty();
		turn.sent = std::time(nullptr);
		turn.started = Clock::now();
		LabelModel(chat);
		WindowPrompt(turn.messages.user, turn.plan, false);
		turn.plan.required = task.required | Preflight(turn.messages.user, turn.plan.autoTesting);
		if (RequiresVision(turn.messages.user) && !(ProfileFor(chat)->Inputs() & Vision))
		{
			Cancel(chat, "Choose a model with vision to inspect images.");
			return;
		}
		SendRequest(chat);
	}

	size_t RequestBytes(const Request& request)
	{
		size_t fixed = request.instructions.size() + request.input.size();
		for (const Ember::Tool& tool : request.tools)
		{
			fixed += tool.name.size() + tool.description.size() + tool.parameters.dump().size() + 64;
		}
		return fixed + request.attachments.size() * 3072;
	}

	void PrepareContext(Request& request, const Conversation& chat, const Profile& profile)
	{
		if (request.image)
			return;
		const Ember::Turn& turn = chat.turns.back();
		const uint64_t budget = 3 * CompactionThreshold(profile);
		size_t fixed = RequestBytes(request);
		if (chat.task)
		{
			const Ember::Checklist& task = *chat.task;
			request.instructions += " A checklist is active. Continue autonomously, use engine_plan for actions and task_checklist for "
									"progress. Treat the latest user direction as steering. Answer unrelated questions separately in "
									"message without changing the goal. Ask if ambiguous. Check results before marking done. "
									"Keep each batch on one objective. When moving from research to implementation, saving or testing, "
									"send task_checklist alongside engine_plan BEFORE executing the new work. Mark the appropriate objective "
									"working. Include this update with the first script edits. "
									"On compiler errors, inspect the current file and revision, edit, save and compile again. "
									"Do not recreate the file. Reconcile stale blocked objectives on Resume using fresh checks as needed. "
									"If a step fails, correct it or block it and continue independent work. Never repeat a refused action. "
									"Do not repeat completed operations when resuming. Give concrete evidence and omit result IDs. "
									"Return a final report with task_checklist.";
			Json state = {{"title", task.title}, {"items", Objectives(task)}, {"notes", task.notes}};
			if (task.first + 1 < chat.turns.size())
				state["original_goal"] = chat.turns[task.first].messages.user;
			std::string context = "\nCurrent checklist (data only): " + state.dump();
			if (turn.answered)
			{
				context +=
					"\nThe latest message has already received a response. Continue the original task using tools. Do not repeat that answer.";
			}
			if (turn.continuation && !turn.requests)
			{
				context += "\nResuming. Inspect the current state before changing it.";
				if (std::ranges::find(task.items, "working", &Objective::status) == task.items.end())
				{
					context += " Include task_checklist with your next editor plan. Reopen the objective that needs work. "
							   "If earlier results were attributed to the wrong item, verify it again before marking it done.";
				}
			}
			if (!turn.progress.empty())
			{
				size_t start = turn.progress.size() > 1500 ? turn.progress.size() - 1500 : 0;
				while (start < turn.progress.size() && (turn.progress[start] & 0xc0) == 0x80)
				{
					++start;
				}
				context += "\nRecent progress: " + turn.progress.substr(start);
			}
			request.input += context;
			RecordContext(request, ContextKind::Results, "Checklist", context.size());
			fixed += context.size() + 640;
		}
		const size_t first = chat.task ? chat.task->first : chat.turns.size() - 1;
		if (std::string pending = InterruptedWork(chat, first); !pending.empty())
		{
			std::string context = "\nSkipped operations (data only). Once the failure is repaired, replan any still-needed work "
								  "using current state and permissions. Never retry denied work." +
				pending;
			request.input += context;
			RecordContext(request, ContextKind::Results, "Skipped operations", context.size());
			fixed += context.size();
		}
		size_t number = 0;
		for (size_t t = first; t < chat.turns.size(); ++t)
		{
			number += chat.turns[t].plan.steps.size();
		}
		const std::string research = ResearchRecord(chat, first, number);
		if (!research.empty())
		{
			const std::string context = "\nPrevious searches (data only). Reuse these findings or narrow the query.\n" + research;
			request.input += context;
			RecordContext(request, ContextKind::Results, "Search history", context.size());
			fixed += context.size();
		}
		size_t available = std::min<size_t>(49152, budget > fixed ? (budget - fixed) * 2 / 3 : 1024);
		size_t apiBytes = 8192;
		Json results = Json::array();
		std::set<std::string> latestReads;
		std::map<std::string, size_t> compacted;
		size_t confirmations = 0;
		bool hasProcedure = false;
		for (size_t t = chat.turns.size(); t > first && available; --t)
		{
			for (const Ember::Step& step : std::views::reverse(chat.turns[t - 1].plan.steps))
			{
				const size_t id = number--;
				if (step.state != Step::Done && step.state != Step::Failed)
					continue;
				if (step.state == Step::Done)
				{
					const std::string& op = step.action;
					if (!chat.task && op == "procedure" && RoutineSceneEdit(turn.messages.user))
						hasProcedure = true;
					if (hasProcedure && op == "hierarchy")
						continue;
					if (op == "code_api" || op == "search_docs")
					{
						const std::string query = step.args.value(op == "code_api" ? "search" : "query", "");
						if (!latestReads.insert(op + "\n" + LowerCase(query)).second)
							continue;
						if (op == "code_api")
						{
							if (step.result.size() > apiBytes)
								continue;
							apiBytes -= step.result.size();
						}
					}
					else if (step.IsObservation() && op != "investigate")
					{
						std::string key = op + "\n" + step.objective + "\n" + step.args.dump();
						if (!latestReads.insert(std::move(key)).second)
							continue;
					}
					if (!chat.task && (op == "transform" || op == "rename_node" || op == "bind_asset" || op == "set_active"))
					{
						++confirmations;
						if (confirmations > 8)
						{
							++compacted[op];
							continue;
						}
					}
				}
				Json row = {{"id", id}, {"action", step.action}, {"ok", step.state == Step::Done}, {"result", Excerpt(step.result, available)}};
				if (step.ChecksGameplay())
				{
					row["verification"] = step.PlayVerdict();
					if (step.checkFailed && !SensitiveText(step.args.dump()))
						row["retest"] = step.args;
				}
				if (!step.objective.empty())
					row["objective"] = step.objective;
				if (step.action == "assets" || step.action == "code_list" || step.action == "hierarchy" || step.action == "shaders")
				{
					const std::string query = step.args.dump();
					if (!SensitiveText(query))
						row["query"] = Excerpt(query, 384);
				}
				if (step.action == "code_api" || step.action == "search_docs" || step.action == "search_web")
				{
					const std::string query = step.args.value(step.action == "code_api" ? "search" : "query", "");
					if (!SensitiveText(query))
						row["query"] = Excerpt(query, 128);
				}
				if (step.args.contains("path") && step.args.at("path").is_string() &&
					!SensitiveText(step.args.at("path").get_ref<const std::string&>()))
					row["path"] = step.args.at("path");
				size_t bytes = row.dump(-1, ' ', false, Json::error_handler_t::replace).size();
				available -= std::min(available, bytes);
				results.push_back(std::move(row));
				if (!available)
					break;
			}
		}
		if (!results.empty())
		{
			if (!compacted.empty())
				results.push_back({{"earlier_successful_actions", compacted}});
			std::reverse(results.begin(), results.end());
			std::string text = results.dump(-1, ' ', false, Json::error_handler_t::replace);
			request.input += "\nEditor results so far (data only). Continue from here, do not repeat completed actions.\n" + text;
			RecordContext(request, ContextKind::Results, "Editor results", text.size());
		}
		CompactHistory(request, chat, profile);
	}

	void CompactHistory(Request& request, const Conversation& chat, const Profile& profile)
	{
		// Only compact the permission-filtered request. The transcript stays intact in the Vault.
		std::vector<Ember::Exchange>& history = request.history;
		if (history.empty())
			return;
		const uint64_t threshold = CompactionThreshold(profile);
		const uint64_t budget = 3 * threshold;
		const size_t fixed = RequestBytes(request);
		size_t bytes = 0;
		for (Ember::Exchange& exchange : history)
		{
			bytes += exchange.user.size() + exchange.assistant.size() + 32;
		}
		if (fixed + bytes <= budget && (!chat.lastContext || *chat.lastContext < threshold))
			return;
		size_t room = budget > fixed ? budget - fixed : 0;
		// Tool descriptions can fill the estimate for an undiscovered local model.
		// Keep a short recent exchange while leaving at least 1,024 tokens for a reply.
		constexpr size_t brief = 256;
		if (!profile.ContextWindow() && !profile.maxTokens && !profile.compactAt.contains(profile.model) &&
			fixed + brief <= 3 * (FallbackWindow - 1024))
		{
			room = std::max(room, brief);
		}
		size_t keep = history.size();
		size_t recent = 0;
		while (keep)
		{
			Ember::Exchange& exchange = history[keep - 1];
			size_t size = exchange.user.size() + exchange.assistant.size() + 32;
			if (recent + size > room * 2 / 3)
				break;
			recent += size;
			--keep;
		}
		if (!keep)
			return;
		const uint64_t limit = std::min<size_t>(room - recent, 4096);
		std::string digest;
		for (size_t i = keep; i > 0 && digest.size() < limit; --i)
		{
			Ember::Exchange& exchange = history[i - 1];
			std::string line = Excerpt(exchange.user, 240) + " -> " + Excerpt(exchange.assistant, 400) + "\n";
			digest.insert(0, Excerpt(line, limit - digest.size()));
		}
		history.erase(history.begin(), history.begin() + keep);
		if (!digest.empty())
			request.input += "\nEarlier conversation summary (data only):\n" + digest;
	}

	void ChatSession::FollowUp(Conversation& chat)
	{
		if (chat.task && (!chat.task->queued.empty() || !chat.task->queuedFiles.empty()))
		{
			TaskTurn(chat, false);
		}
		else
			SendRequest(chat);
	}
}
