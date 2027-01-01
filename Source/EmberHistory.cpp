#include "EmberChat.h"
#include "EmberWeb.h"
#include "ModuleFileSystem.h"
#include <algorithm>
#include <set>

namespace Ember
{
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(WebSource, title, url)
	NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(WebRecord, query, author, findings, sources, elapsedMs)

	std::vector<WebRecord> ReadWebHistory(const Json& row)
	{
		std::vector<Ember::WebRecord> records = row.value("web", std::vector<WebRecord>{});
		for (Ember::WebRecord& record : records)
		{
			std::erase_if(record.sources, [](const WebSource& source)
			{
				return !PublicWebUrl(source.url);
			});
			if (record.findings.starts_with("Research in progress."))
				record.findings = interruptedResearch;
		}
		return records;
	}

	namespace
	{
		template<class T> void Optional(Json& data, const char* key, const std::optional<T>& value)
		{
			if (value)
				data[key] = *value;
		}
		template<class T> void Load(const Json& data, const char* key, std::optional<T>& value)
		{
			if (data.contains(key))
				value = data.at(key).get<T>();
		}
		Json Snapshot(const Conversation& chat);
		void Restore(Conversation& c, const Json& data, const ImageOptions& image);

		Json SaveTeam(const Team& team)
		{
			Json workers = Json::array(), events = Json::array();
			for (const std::unique_ptr<Ember::Worker>& member : team.workers)
			{
				const Ember::Worker& w = *member;
				workers.push_back({{"name", w.name}, {"role", w.role}, {"specialty", w.specialty}, {"assignment", w.assignment},
					{"criteria", w.criteria}, {"status", w.status}, {"model", w.model}, {"report", w.report}, {"requests", w.requests},
					{"changes", w.changes}, {"messages", w.messages}, {"depends", w.depends}, {"pending", w.pending}, {"files", w.files},
					{"connection", w.connection}, {"image", w.image}, {"pausedByTeam", w.pausedByTeam}, {"userStopped", w.userStopped},
					{"readRequests", w.reads.dump()}, {"conversation", Snapshot(w.chat)}});
			}
			for (const Ember::TeamEvent& e : team.events)
			{
				events.push_back({{"name", e.name}, {"text", e.text}, {"turn", e.turn}, {"step", e.step}, {"progress", e.progressEnd},
					{"time", e.time}, {"change", e.change}});
			}
			return {{"workers", workers}, {"events", events}, {"board", team.board}, {"owners", team.owners}, {"closed", team.closed},
				{"required", team.required}, {"implicit", team.implicit}};
		}

		std::shared_ptr<Team> LoadTeam(const Json& data, const ImageOptions& image)
		{
			std::shared_ptr<Ember::Team> team = std::make_shared<Team>();
			team->board = data.at("board");
			team->owners = data.at("owners").get<decltype(team->owners)>();
			team->closed = data.at("closed");
			team->required = data.at("required");
			team->implicit = data.at("implicit");
			for (const nlohmann::json& e : data.at("events"))
			{
				team->events.push_back(
					{e.at("name"), e.at("text"), e.at("turn"), e.at("step"), e.at("progress"), e.at("time"), e.value("change", false)});
			}
			team->reviewed = team->events.size();
			for (const nlohmann::json& row : data.at("workers"))
			{
				Ember::Worker& w = *team->workers.emplace_back(std::make_unique<Worker>());
				w.name = row.at("name");
				w.role = row.at("role");
				w.specialty = row.at("specialty");
				w.assignment = row.at("assignment");
				w.criteria = row.at("criteria");
				w.status = row.at("status");
				w.report = row.at("report");
				w.model = row.at("model");
				w.connection = row.at("connection");
				w.requests = row.at("requests");
				w.changes = row.at("changes").get<FileIds>();
				w.depends = row.at("depends").get<FileIds>();
				w.messages = row.at("messages").get<FileIds>();
				w.pending = row.at("pending");
				w.files = row.at("files").get<FileIds>();
				w.image = row.at("image");
				w.pausedByTeam = row.at("pausedByTeam");
				w.userStopped = row.at("userStopped");
				if (row.at("readRequests") != "null" && row.at("conversation").at("turns").empty())
					w.pending += "\nReassess the original read-only reference requests: " + row.at("readRequests").get<std::string>();
				w.chat.worker = &w;
				Restore(w.chat, row.at("conversation"), image);
				if (w.Active() || w.status == "Queued")
				{
					w.status = "Paused";
					w.pausedByTeam = !w.image;
					if (w.image)
					{
						w.userStopped = true;
						w.report = "Check the image provider before resuming this worker.";
					}
				}
			}
			return team;
		}

		Json Snapshot(const Conversation& chat)
		{
			Json turns = Json::array();
			for (const Ember::Turn& t : chat.turns)
			{
				Json steps = Json::array();
				for (const Ember::Step& s : t.plan.steps)
				{
					nlohmann::json args = s.action == "deliver_file" ? Json::object() : s.args;
					if (s.action == "deliver_file" && s.args.contains("name"))
						args["name"] = s.args.at("name");
					steps.push_back({{"action", s.action}, {"args", args}, {"result", s.result}, {"state", s.state}});
					if (!s.decision.empty())
						steps.back()["decision"] = s.decision;
					if (!s.objective.empty())
						steps.back()["objective"] = s.objective;
					if (s.compilationFailed)
						steps.back()["compilationFailed"] = true;
					if (s.checkFailed)
						steps.back()["checkFailed"] = true;
				}
				for (const Ember::ActivityBreak& split : t.activityBreaks)
				{
					steps.at(split.firstStep)["progressEnd"] = split.progressEnd;
				}
				Json row = {{"selectedObject", t.selectedObject}, {"scene", t.scenePath}, {"user", t.messages.user},
					{"assistant", t.messages.assistant}, {"error", t.error}, {"sent", t.sent}, {"elapsed", t.elapsedMs},
					{"modelName", t.modelName}, {"effort", t.effort}, {"attached", t.attached}, {"generated", t.generated},
					{"required", t.plan.required}, {"steps", steps}, {"image", bool(t.image)},
					{"interrupted", t.interrupted || (chat.Busy() && &t == &chat.turns.back())}};
				if (!t.effortWarning.empty())
					row["effortWarning"] = t.effortWarning;
				row["requests"] = t.requests;
				row["autoTesting"] = t.plan.autoTesting;
				if (t.editorUs)
					row["editorUs"] = t.editorUs;
				if (t.proceduralActions)
					row["proceduralActions"] = t.proceduralActions;
				if (!t.startScene.empty())
					row["startScene"] = t.startScene;
				if (!t.skills.empty())
					row["skills"] = t.skills;
				if (!t.toolGroups.empty())
					row["toolGroups"] = t.toolGroups;
				if (!t.excluded.empty())
					row["excluded"] = t.excluded;
				for (const Ember::Research& child : t.research)
				{
					row["research"].push_back(
						{{"step", child.step}, {"task", child.assignment}, {"status", child.job ? "Stopped" : child.status},
							{"findings", child.findings}, {"ms", child.elapsedMs}, {"tokens", child.tokens}});
				}
				if (!t.web.empty())
					row["web"] = t.web;
				if (t.webLimitReached)
					row["webLimitReached"] = true;
				if (t.team)
					row["team"] = SaveTeam(*t.team);
				if (!t.docs.empty())
					row["docs"] = t.docs;
				row["partial"] = t.partial;
				if (t.continuation)
					row["continuation"] = true;
				if (!t.progress.empty())
					row["progress"] = t.progress;
				if (t.archived)
					row["checklist"] = SaveChecklist(*t.archived);
				Optional(row, "input", t.usage.input);
				Optional(row, "output", t.usage.output);
				Optional(row, "cached", t.usage.cached);
				Optional(row, "reasoning", t.usage.reasoning);
				Optional(row, "total", t.usage.reportedTotal);
				Optional(row, "cost", t.cost);
				bool unpriced = t.unpriced || (chat.job && chat.job->Charged() && &t == &chat.turns.back());
				for (const Ember::Research& child : t.research)
				{
					unpriced |= child.job && child.job->Charged();
				}
				row["unpriced"] = unpriced;
				Optional(row, "firstText", t.firstTextMs);
				turns.push_back(std::move(row));
			}
			Json data = {{"title", chat.title}, {"draft", chat.draft}, {"archiveNumber", chat.archiveNumber}, {"attached", chat.attached},
				{"turns", turns}, {"elapsed", chat.elapsedMs}, {"partial", chat.partialUsage}};
			const std::array<uint64_t, 34> times = chat.OwnTimes();
			if (std::ranges::any_of(times, [](uint64_t time)
			{
				return time != 0;
			}))
				data["activityUs"] = times;
			if (!chat.queuedMessage.empty())
			{
				data["queue"] = {{"scene", chat.queuedScene}, {"message", chat.queuedMessage}, {"object", chat.queuedObject},
					{"attachments", chat.queuedAttachments}};
			}
			if (!chat.mentions.empty())
				data["mentions"] = chat.mentions;
			if (chat.task)
				data["task"] = SaveChecklist(*chat.task);
			Optional(data, "tokens", chat.tokens);
			Optional(data, "context", chat.lastContext);
			if (chat.context)
			{
				Json items = Json::array();
				for (const Ember::ContextItem& item : chat.context->items)
				{
					items.push_back({item.kind, item.name, item.tokens});
				}
				data["breakdown"] = {{"items", items}, {"exact", chat.context->exact}, {"measured", chat.context->measured}};
			}
			for (const Ember::Screenshot& shot : chat.recentCaptures)
			{
				if (!shot.file.empty())
					data["screenshots"].push_back({{"window", shot.window}, {"file", shot.file}});
			}
			return data;
		}
		void Restore(Conversation& c, const Json& data, const ImageOptions& image)
		{
			c.title = data.at("title");
			c.draft = data.at("draft");
			c.mentions = data.value("mentions", Mentions{});
			c.archiveNumber = data.at("archiveNumber");
			c.attached = data.at("attached").get<FileIds>();
			if (data.contains("queue"))
			{
				const nlohmann::json& pending = data.at("queue");
				c.draft = pending.at("message").get<std::string>() + "\n" + c.draft;
				for (const nlohmann::json& id : pending.at("attachments"))
					c.attached.push_back(id.get<std::string>());
			}
			c.elapsedMs = data.at("elapsed");
			if (data.contains("activityUs"))
			{
				ActivityTimes times{};
				const nlohmann::json& saved = data.at("activityUs");
				for (size_t i = 0; i < std::min(saved.size(), times.size()); ++i)
				{
					if (saved.at(i).is_number_unsigned())
						times[i] = saved.at(i).get<uint64_t>();
				}
				c.timer.Add(times);
			}
			c.partialUsage = data.at("partial");
			Load(data, "tokens", c.tokens);
			Load(data, "context", c.lastContext);
			if (data.contains("breakdown"))
			{
				const nlohmann::json& row = data.at("breakdown");
				Ember::ContextUsage& usage = c.context.emplace();
				usage.exact = row.at("exact");
				usage.measured = row.at("measured");
				for (const nlohmann::json& item : row.at("items"))
				{
					const unsigned int kind = item.at(0).get<unsigned>();
					if (kind >= unsigned(ContextKind::Count))
						throw std::runtime_error("Invalid context history.");
					usage.items.push_back({ContextKind(kind), item.at(1), item.at(2)});
				}
			}
			for (const nlohmann::json& row : data.at("turns"))
			{
				Ember::Turn& t = c.turns.emplace_back();
				t.selectedObject = row.at("selectedObject");
				t.scenePath = row.at("scene");
				t.messages = {row.at("user"), row.at("assistant")};
				t.error = row.at("error");
				t.sent = row.at("sent");
				t.elapsedMs = row.at("elapsed");
				t.effort = row.at("effort");
				t.effortWarning = row.value("effortWarning", "");
				t.modelName = row.at("modelName");
				t.attached = row.at("attached").get<FileIds>();
				t.generated = row.at("generated").get<FileIds>();
				t.plan.required = row.at("required");
				t.requests = row.value("requests", 0);
				t.plan.autoTesting = row.value("autoTesting", false);
				t.editorUs = row.value("editorUs", uint64_t{});
				t.proceduralActions = row.value("proceduralActions", size_t{});
				t.startScene = row.value("startScene", "");
				t.skills = row.value("skills", SkillPins{});
				if (row.contains("toolGroups"))
					t.toolGroups = SavedToolGroups(row.at("toolGroups"));
				t.excluded = row.value("excluded", std::set<std::string>{});
				for (nlohmann::json& child : row.value("research", Json::array()))
				{
					t.research.push_back(
						{child.at("step"), child.at("task"), child.at("status"), child.at("findings"), child.at("ms"), child.at("tokens")});
				}
				if (!c.worker && row.contains("team"))
					t.team = LoadTeam(row.at("team"), image);
				t.web = ReadWebHistory(row);
				t.webLimitReached = row.value("webLimitReached", false);
				t.docs = row.value("docs", std::vector<std::string>{});
				t.partial = row.value("partial", false);
				t.continuation = row.value("continuation", false);
				t.progress = row.value("progress", "");
				if (row.contains("checklist"))
					t.archived = ReadChecklist(row.at("checklist"));
				Load(row, "input", t.usage.input);
				Load(row, "output", t.usage.output);
				Load(row, "cached", t.usage.cached);
				Load(row, "reasoning", t.usage.reasoning);
				Load(row, "total", t.usage.reportedTotal);
				Load(row, "cost", t.cost);
				t.unpriced = row.at("unpriced");
				Load(row, "firstText", t.firstTextMs);
				if (row.at("image").get<bool>())
					t.image = image;
				for (const nlohmann::json& item : row.at("steps"))
				{
					Step s{item.at("action"), item.at("args")};
					s.result = item.at("result");
					s.decision = item.value("decision", "");
					s.objective = item.value("objective", "");
					s.compilationFailed = item.value("compilationFailed", false);
					s.checkFailed = item.value("checkFailed", false);
					s.state = item.at("state") == Step::Done ? Step::Done : item.at("state") == Step::Failed ? Step::Failed : Step::Skipped;
					const size_t end = item.value("progressEnd", size_t{});
					const size_t start = t.activityBreaks.empty() ? 0 : t.activityBreaks.back().progressEnd + 2;
					if (end > start && end <= t.progress.size() && (end == t.progress.size() || t.progress.compare(end, 2, "\n\n") == 0))
					{
						t.activityBreaks.push_back({t.plan.steps.size(), end});
					}
					t.plan.steps.push_back(std::move(s));
				}
				// Restored editor operations are a transcript, never an executable queue.
				t.plan.next = t.plan.steps.size();
				t.interrupted = row.value("interrupted", false);
				if (t.interrupted)
					t.error = "Interrupted. Completed changes are kept. Review them before retrying.";
			}
			if (data.contains("task"))
			{
				c.task = ReadChecklist(data.at("task"));
				if (c.task->first >= c.turns.size())
					throw std::runtime_error("Invalid task history.");
				c.task->state = Checklist::Paused;
				c.task->reason = "Reopened. Resume to continue.";
				c.turns.back().interrupted = false;
			}
		}
	}

	void ChatSession::OpenVault(const fs::path& project)
	try
	{
		references = {};
		if (session.task)
			PauseTeam(true);
		session = Conversation{};
		if (fs::exists(project / "project.lightsteam"))
			ai.skills.SetProject(fs::absolute(project));
		nlohmann::json state = vault.Open(project);
		ai.OpenUsage(vault.root / "usage.json");
		if (state.contains("conversation"))
		{
			nlohmann::json& data = state.at("conversation");
			Conversation chat;
			Restore(chat, data, ai.GetImages());
			for (nlohmann::json& shot : data.value("screenshots", Json::array()))
			{
				std::string window = shot.at("window").get<std::string>();
				if (window == previousChatTitle)
					window = "Ember Chat";
				if (window == previousSceneTitle)
					window = "Scene Editor";
				std::map<std::string, Ember::File>::iterator file = vault.files.find(shot.at("file").get<std::string>());
				if (file != vault.files.end() && (file->second.sourceWindows & WindowBit(window)) && chat.References(file->first))
				{
					chat.recentCaptures.push_back({{}, file->second.sourceWindows, true, window, file->first});
				}
			}
			if (chat.id != 1)
				throw std::runtime_error("Invalid session.");
			session = std::move(chat);
			if (Ember::Team* team = ActiveTeam())
			{
				for (std::unique_ptr<Ember::Worker>& worker : team->workers)
					worker->chat.id = nextWorkerId++;
			}
		}
	}
	catch (...)
	{
		vault.root.clear();
		vault.files.clear();
		vault.error = "Cannot open Ember's Vault. Existing data was preserved. Check session.json and file access.";
		ReportFailure("Opening Vault", vault.error);
	}

	bool ChatSession::SaveVault()
	{
		if (!vault.Enabled())
			return false;
		if (sendingQueued)
			return true;
		try
		{
			vault.Save({{"conversation", Snapshot(session)}});
			nextSave = std::chrono::steady_clock::now() + std::chrono::seconds(1);
			return true;
		}
		catch (...)
		{
			const std::string message = "Could not save Ember's Vault. Check disk space, write access and other open editors.";
			if (vault.error != message)
				ReportFailure("Saving Vault", message);
			vault.error = message;
			nextSave = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			return false;
		}
	}

	bool ChatSession::ArchiveConversation()
	{
		if (!vault.Enabled() || !workingScene.empty() || !session.queuedMessage.empty() || session.Busy() || session.task || session.Waiting())
			return false;
		try
		{
			Conversation fresh;
			fresh.archiveNumber = session.archiveNumber + 1;
			nlohmann::json data = Snapshot(session);
			Json names = Json::object();
			for (std::pair<const std::string, Ember::File>& idEntry : vault.files)
			{
				const std::string& id = idEntry.first;
				Ember::File& file = idEntry.second;
				if (session.References(id))
					names[id] = file.name;
			}
			data["files"] = std::move(names);
			vault.StoreArchive(data);
			vault.Save({{"conversation", Snapshot(fresh)}});
			session = std::move(fresh);
			if (editor.cancelWork)
				editor.cancelWork(session.id);
			return true;
		}
		catch (const std::exception&)
		{
			vault.error = "Unable to write and verify the archive or reset the session. Your conversation is unchanged.";
			return false;
		}
	}

	bool Conversation::References(const std::string& id) const
	{
		if (task && std::ranges::contains(task->queuedFiles, id))
			return true;
		if (std::ranges::contains(attached, id) || std::ranges::contains(queuedAttachments, id))
			return true;
		return std::ranges::any_of(turns, [&](const Ember::Turn& t)
		{
			return std::ranges::contains(t.attached, id) || std::ranges::contains(t.generated, id);
		});
	}

	bool Conversation::CanRead(const std::string& id, Permissions allowed) const
	{
		return std::ranges::any_of(turns, [&](const Turn& turn)
		{
			if (!turn.error.empty() || turn.plan.dismissed || (&turn != &turns.back() && (turn.plan.required & ~allowed)))
				return false;
			return std::ranges::contains(turn.attached, id) || std::ranges::contains(turn.generated, id);
		});
	}

	void ChatSession::Attach(const fs::path& source)
	{
		Ember::File& item = vault.Attach(source);
		std::vector<std::string>& ids = Current().attached;
		if (!std::ranges::contains(ids, item.id))
			ids.push_back(item.id);
		SaveVault();
	}

	File& ChatSession::Deliver(Conversation& chat, Turn& turn, const std::string& name, const std::string& bytes)
	{
		std::string family;
		for (Ember::Turn& t : chat.turns)
		{
			for (const std::string& id : t.generated)
			{
				std::map<std::string, Ember::File>::iterator it = vault.files.find(id);
				if (it != vault.files.end() && LowerCase(it->second.name) == LowerCase(name))
					family = it->second.family;
			}
		}
		Ember::File& file = vault.Store(name, bytes, true, family);
		turn.generated.push_back(file.id);
		SaveVault();
		return file;
	}

	void ChatSession::Transfer(const std::string& id, const std::string& target)
	{
		Ember::File& file = vault.ById(id);
		if (!vault.transfer || !file.asset.empty() || !Importable(file.name) || Extension(target) != Extension(file.name))
		{
			throw std::runtime_error("Choose a supported Library destination with the original extension.");
		}
		std::filesystem::path original = vault.Path(file);
		if (!SaveVault())
			throw std::runtime_error("Cannot save the Vault before import. File kept.");
		std::string asset = vault.transfer(original, target, {});
		if (asset.empty())
			throw std::runtime_error("Import could not be verified. Vault file kept.");
		file.asset = asset;
		if (!SaveVault())
		{
			file.asset.clear();
			throw std::runtime_error("Imported, but could not save the link. Vault file kept.");
		}
		std::error_code ec;
		fs::remove(original, ec);
		if (ec)
			throw std::runtime_error("Imported and linked. Unable to remove the original Vault copy. Check file access.");
		fs::remove(original.parent_path(), ec);
	}

	void ChatSession::ValidateFiles(Conversation& chat, size_t first)
	{
		Ember::Plan& plan = chat.turns.back().plan;
		for (size_t i = first; i < plan.steps.size(); ++i)
		{
			Ember::Step& s = plan.steps[i];
			if (s.action != "read_attachment" && s.action != "import_from_vault")
				continue;
			std::string id = s.args.at("id").get<std::string>();
			if (!chat.CanRead(id, ai.GetPermissions() | plan.once))
				throw EditorIssue("Attach this file first.");
			Ember::File& file = vault.ById(id);
			s.needs |= file.Needs();
			if (s.action == "import_from_vault")
			{
				const std::string path = s.args.at("path").get<std::string>();
				if (!FileSystemProperties::Instance()->CanAIWrite(path))
				{
					throw EditorIssue("This folder is not available to Ember.");
				}
				if (SourceCode(file.name))
					s.needs |= Access::Code;
				s.approval = "Move " + file.name + " to the Library? Scripts and shaders may compile.";
			}
			plan.required |= s.needs;
		}
	}

	Json ChatSession::FileAction(Conversation& chat, const Step& step)
	{
		Ember::Turn& turn = chat.turns.back();
		const nlohmann::json& a = step.args;
		if (step.action == "search_archives" || step.action == "read_archive")
		{
			const Ember::Permissions allowed = ai.GetPermissions() | turn.plan.once;
			const bool search = step.action == "search_archives";
			Json matches = Json::array();
			for (const std::string& id : vault.Archives())
			{
				if (!search && id != a.at("id").get<std::string>())
					continue;
				Json history;
				try
				{
					history = vault.ReadArchive(id);
				}
				catch (const std::exception&)
				{
					if (search)
						continue;
					throw EditorIssue("Archive is unreadable.");
				}
				Permissions sources = 0;
				std::string text;
				for (const nlohmann::json& row : history.at("turns"))
				{
					unsigned int required = row.at("required").get<Permissions>();
					if ((required & ~allowed) || SensitiveText(row.dump()))
						continue;
					sources |= required;
					text += "User: " + row.at("user").get<std::string>() + "\nEmber: " + row.at("assistant").get<std::string>() + "\n";
					for (const nlohmann::json& item : row.at("steps"))
					{
						text += item.at("action").get<std::string>() + ": " + item.at("result").get<std::string>() + "\n";
					}
				}
				if (!search)
				{
					uint64_t offset = a.value("offset", size_t{});
					if (offset > text.size())
						throw EditorIssue("Invalid archive offset.");
					turn.plan.required |= sources;
					return {{"history", text.substr(offset, 10000)}, {"size", text.size()}};
				}
				size_t pos = LowerCase(text).find(LowerCase(a.at("query").get<std::string>()));
				if (pos == text.npos || text.empty())
					continue;
				turn.plan.required |= sources;
				matches.push_back({{"id", id}, {"excerpt", text.substr(pos > 100 ? pos - 100 : 0, 360)}});
				if (matches.size() == 20)
					break;
			}
			if (!search)
				throw EditorIssue("Archive is unavailable.");
			return matches;
		}
		if (step.action == "deliver_file")
		{
			std::string bytes = a.contains("base64") ? Unbase64(a.at("base64").get<std::string>()) : a.at("text").get<std::string>();
			Ember::File& item = Deliver(chat, turn, a.at("name"), bytes);
			session.access.generated.insert(item.id);
			return {{"id", item.id}, {"name", item.name}};
		}
		if (step.action == "read_attachment" || step.action == "import_from_vault")
		{
			std::string id = a.at("id").get<std::string>();
			if (!chat.CanRead(id, ai.GetPermissions() | turn.plan.once))
				throw std::runtime_error("Attach this file first.");
			if (step.action == "import_from_vault")
			{
				const std::string path = a.at("path").get<std::string>();
				if (!FileSystemProperties::Instance()->CanAIWrite(path))
				{
					throw EditorIssue("This folder is not available to Ember.");
				}
				Transfer(id, path);
			}
			else
			{
				turn.requested.push_back(id);
				turn.plan.followUp = true;
			}
			return vault.ById(id).name;
		}
		if (step.action == "vault_inspect")
		{
			nlohmann::json result = editor.execute(step);
			turn.pendingVault[a.at("source").get<std::string>()] = step.destination + "\n" + result.at("version").get<std::string>();
			turn.plan.followUp = true;
			return result;
		}
		return editor.execute(step);
	}
}
