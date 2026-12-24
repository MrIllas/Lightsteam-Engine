#include "EmberChat.h"
#include <algorithm>
#include <set>

namespace Ember
{
	namespace
	{
		template<class T>
		void Optional(Json& data, const char* key, const std::optional<T>& value)
		{
			if (value) data[key] = *value;
		}
		template<class T>
		void Load(const Json& data, const char* key, std::optional<T>& value)
		{
			if (data.contains(key)) value = data.at(key).get<T>();
		}
		Json Snapshot(const Conversation& chat)
		{
			Json turns = Json::array();
			for (auto& t : chat.turns)
			{
				Json steps = Json::array();
				for (auto& s : t.plan.steps)
				{
					auto args = s.action == "deliver_file" ? Json::object() : s.args;
					if (s.action == "deliver_file" && s.args.contains("name")) args["name"] = s.args.at("name");
					steps.push_back({{"action", s.action}, {"args", args}, {"result", s.result}, {"state", s.state}});
					if (!s.decision.empty()) steps.back()["decision"] = s.decision;
					if (!s.objective.empty()) steps.back()["objective"] = s.objective;
					if (s.compilationFailed) steps.back()["compilationFailed"] = true;
					if (s.checkFailed) steps.back()["checkFailed"] = true;
				}
				Json row = {{"user", t.messages.user}, {"assistant", t.messages.assistant}, {"error", t.error},
					{"sent", t.sent}, {"elapsed", t.elapsedMs}, {"modelName", t.modelName}, {"effort", t.effort},
					{"attached", t.attached}, {"generated", t.generated}, {"required", t.plan.required}, {"steps", steps},
					{"image", bool(t.image)}, {"interrupted", t.interrupted || (chat.Busy() && &t == &chat.turns.back())}};
				if (!t.effortWarning.empty()) row["effortWarning"] = t.effortWarning;
				row["requests"] = t.requests;
				row["autoTesting"] = t.plan.autoTesting;
				if (t.editorUs) row["editorUs"] = t.editorUs;
				if (t.proceduralActions) row["proceduralActions"] = t.proceduralActions;
				if (!t.skills.empty()) row["skills"] = t.skills;
				if (!t.toolGroups.empty()) row["toolGroups"] = t.toolGroups;
				if (!t.excluded.empty()) row["excluded"] = t.excluded;
				for (auto& child : t.research)
				{
					row["research"].push_back({{"step", child.step}, {"task", child.assignment}, {"status", child.job ? "Stopped" : child.status},
						{"findings", child.findings}, {"ms", child.elapsedMs}, {"tokens", child.tokens}});
				}
				if (!t.docs.empty()) row["docs"] = t.docs;
				row["partial"] = t.partial;
				if (t.continuation) row["continuation"] = true;
				if (!t.progress.empty()) row["progress"] = t.progress;
				if (t.archived) row["checklist"] = SaveChecklist(*t.archived);
				Optional(row, "input", t.usage.input);
				Optional(row, "output", t.usage.output);
				Optional(row, "cached", t.usage.cached);
				Optional(row, "reasoning", t.usage.reasoning);
				Optional(row, "total", t.usage.reportedTotal);
				Optional(row, "cost", t.cost);
				bool unpriced = t.unpriced || (chat.job && chat.job->Charged() && &t == &chat.turns.back());
				for (auto& child : t.research)
				{
					unpriced |= child.job && child.job->Charged();
				}
				row["unpriced"] = unpriced;
				Optional(row, "firstText", t.firstTextMs);
				turns.push_back(std::move(row));
			}
			Json data = {{"id", chat.id}, {"title", chat.title}, {"draft", chat.draft}, {"pinned", chat.pinned},
				{"attached", chat.attached}, {"turns", turns}, {"elapsed", chat.elapsedMs}, {"partial", chat.partialUsage}};
			if (!chat.mentions.empty()) data["mentions"] = chat.mentions;
			if (chat.task) data["task"] = SaveChecklist(*chat.task);
			Optional(data, "tokens", chat.tokens);
			Optional(data, "context", chat.lastContext);
			if (chat.context)
			{
				Json items = Json::array();
				for (auto& item : chat.context->items)
				{
					items.push_back({item.kind, item.name, item.tokens});
				}
				data["breakdown"] = {{"items", items}, {"exact", chat.context->exact}, {"measured", chat.context->measured}};
			}
			for (auto& shot : chat.recentCaptures)
			{
				if (!shot.file.empty()) data["screenshots"].push_back({{"window", shot.window}, {"file", shot.file}});
			}
			return data;
		}
		void Restore(Conversation& c, const Json& data, const ImageOptions& image)
		{
			c.id = data.at("id");
			c.title = data.at("title");
			c.draft = data.at("draft");
			c.mentions = data.value("mentions", Mentions{});
			c.pinned = data.at("pinned");
			c.attached = data.at("attached").get<FileIds>();
			c.elapsedMs = data.at("elapsed");
			c.partialUsage = data.at("partial");
			Load(data, "tokens", c.tokens);
			Load(data, "context", c.lastContext);
			if (data.contains("breakdown"))
			{
				auto& row = data.at("breakdown");
				auto& usage = c.context.emplace();
				usage.exact = row.at("exact");
				usage.measured = row.at("measured");
				for (auto& item : row.at("items"))
				{
					const auto kind = item.at(0).get<unsigned>();
					if (kind >= unsigned(ContextKind::Count)) throw std::runtime_error("Invalid context history.");
					usage.items.push_back({ContextKind(kind), item.at(1), item.at(2)});
				}
			}
			for (auto& row : data.at("turns"))
			{
				auto& t = c.turns.emplace_back();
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
				t.plan.autoTesting = row.value("autoTesting", true);
				t.editorUs = row.value("editorUs", uint64_t{});
				t.proceduralActions = row.value("proceduralActions", size_t{});
				t.skills = row.value("skills", SkillPins{});
				if (row.contains("toolGroups")) t.toolGroups = SavedToolGroups(row.at("toolGroups"));
				t.excluded = row.value("excluded", std::set<std::string>{});
				for (auto& child : row.value("research", Json::array()))
				{
					t.research.push_back({child.at("step"), child.at("task"), child.at("status"), child.at("findings"), child.at("ms"), child.at("tokens")});
				}
				t.docs = row.value("docs", std::vector<std::string>{});
				t.partial = row.value("partial", false);
				t.continuation = row.value("continuation", false);
				t.progress = row.value("progress", "");
				if (row.contains("checklist")) t.archived = ReadChecklist(row.at("checklist"));
				Load(row, "input", t.usage.input);
				Load(row, "output", t.usage.output);
				Load(row, "cached", t.usage.cached);
				Load(row, "reasoning", t.usage.reasoning);
				Load(row, "total", t.usage.reportedTotal);
				Load(row, "cost", t.cost);
				// Chats saved before prices were recorded cannot be priced later.
				t.unpriced = row.value("unpriced", t.requests > 0 || t.usage.Total().has_value());
				Load(row, "firstText", t.firstTextMs);
				if (row.at("image").get<bool>()) t.image = image;
				for (auto& item : row.at("steps"))
				{
					Step s{item.at("action"), item.at("args")};
					s.result = item.at("result");
					s.decision = item.value("decision", "");
					s.objective = item.value("objective", "");
					s.compilationFailed = item.value("compilationFailed", false);
					s.checkFailed = item.value("checkFailed", false);
					s.state = item.at("state") == Step::Done ? Step::Done : item.at("state") == Step::Failed ? Step::Failed
																											 : Step::Skipped;
					t.plan.steps.push_back(std::move(s));
				}
				// Restored editor operations are a transcript, never an executable queue.
				t.plan.next = t.plan.steps.size();
				t.interrupted = row.value("interrupted", false);
				if (t.interrupted) t.error = "Interrupted. Completed changes are kept. Review them before retrying.";
			}
			if (data.contains("task"))
			{
				c.task = ReadChecklist(data.at("task"));
				if (c.task->first >= c.turns.size()) throw std::runtime_error("Invalid task history.");
				c.task->state = Checklist::Paused;
				c.task->reason = "Reopened. Resume to continue.";
				c.turns.back().interrupted = false;
			}
		}
	}

	void Chats::OpenVault(const fs::path& project)
	try
	{
		for (auto& chat : threads)
		{
			chat.access = {};
		}
		if (fs::exists(project / "project.lightsteam")) ai.skills.SetProject(fs::absolute(project));
		auto state = vault.Open(project);
		ai.OpenUsage(vault.root / "usage.json");
		std::list<Conversation> loaded;
		std::set<int> ids;
		for (const auto& data : state["chats"])
		{
			auto& chat = loaded.emplace_back();
			Restore(chat, data, ai.GetImages());
			for (auto& shot : data.value("screenshots", Json::array()))
			{
				auto window = shot.at("window").get<std::string>();
				auto file = vault.files.find(shot.at("file").get<std::string>());
				if (file != vault.files.end() && (file->second.sourceWindows & WindowBit(window)) && chat.References(file->first))
				{
					chat.recentCaptures.push_back({{}, file->second.sourceWindows, true, window, file->first});
				}
			}
			if (chat.id <= 0 || chat.id >= INT_MAX || !ids.insert(chat.id).second) throw std::runtime_error("Invalid chat ID.");
			nextId = std::max(nextId, chat.id + 1);
		}
		if (!loaded.empty()) threads.swap(loaded);
	}
	catch (...)
	{
		vault.root.clear();
		vault.files.clear();
		vault.error = "Cannot open Ember's Vault. Existing data was preserved. Check vault.json and file access.";
		ReportFailure("Opening Vault", vault.error);
	}

	bool Chats::SaveVault()
	{
		if (!vault.Enabled()) return false;
		try
		{
			Json chats = Json::array();
			for (auto& chat : threads)
			{
				chats.push_back(Snapshot(chat));
			}
			vault.Save({{"chats", std::move(chats)}});
			nextSave = std::chrono::steady_clock::now() + std::chrono::seconds(1);
			return true;
		}
		catch (...)
		{
			const std::string message = "Could not save Ember's Vault. Check disk space, write access and other open editors.";
			if (vault.error != message) ReportFailure("Saving Vault", message);
			vault.error = message;
			nextSave = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			return false;
		}
	}

	bool Conversation::References(const std::string& id) const
	{
		if (task && std::ranges::contains(task->queuedFiles, id)) return true;
		if (std::ranges::contains(attached, id)) return true;
		return std::ranges::any_of(turns, [&](auto& t)
		{
			return std::ranges::contains(t.attached, id) || std::ranges::contains(t.generated, id);
		});
	}

	bool Conversation::CanRead(const std::string& id, Permissions allowed) const
	{
		return std::ranges::any_of(turns, [&](const Turn& turn)
		{
			if (!turn.error.empty() || turn.plan.dismissed || (&turn != &turns.back() && (turn.plan.required & ~allowed))) return false;
			return std::ranges::contains(turn.attached, id) || std::ranges::contains(turn.generated, id);
		});
	}

	void Chats::Attach(const fs::path& source)
	{
		auto& item = vault.Attach(source);
		auto& ids = Current().attached;
		if (!std::ranges::contains(ids, item.id)) ids.push_back(item.id);
		SaveVault();
	}

	File& Chats::Deliver(Conversation& chat, Turn& turn, const std::string& name, const std::string& bytes)
	{
		std::string family;
		for (auto& t : chat.turns)
		{
			for (const auto& id : t.generated)
			{
				auto it = vault.files.find(id);
				if (it != vault.files.end() && LowerCase(it->second.name) == LowerCase(name)) family = it->second.family;
			}
		}
		auto& file = vault.Store(name, bytes, true, family);
		turn.generated.push_back(file.id);
		SaveVault();
		return file;
	}

	void Chats::Transfer(const std::string& id, const std::string& target)
	{
		auto& file = vault.ById(id);
		if (!vault.transfer || !file.asset.empty() || !Importable(file.name) || Extension(target) != Extension(file.name))
		{
			throw std::runtime_error("Choose a supported Library destination with the original extension.");
		}
		auto original = vault.Path(file);
		if (!SaveVault()) throw std::runtime_error("Cannot save the Vault before import. File kept.");
		auto asset = vault.transfer(original, target);
		if (asset.empty()) throw std::runtime_error("Import could not be verified. Vault file kept.");
		file.asset = asset;
		if (!SaveVault())
		{
			file.asset.clear();
			throw std::runtime_error("Imported, but could not save the link. Vault file kept.");
		}
		std::error_code ec;
		fs::remove(original, ec);
		if (ec) throw std::runtime_error("Imported and linked. Unable to remove the original Vault copy. Check file access.");
		fs::remove(original.parent_path(), ec);
	}

	void Chats::ValidateFiles(Conversation& chat, size_t first)
	{
		auto& plan = chat.turns.back().plan;
		for (size_t i = first; i < plan.steps.size(); ++i)
		{
			auto& s = plan.steps[i];
			if (s.action != "read_attachment" && s.action != "import_from_vault") continue;
			auto id = s.args.at("id").get<std::string>();
			if (!chat.CanRead(id, ai.GetPermissions() | plan.once)) throw EditorIssue("Attach this file first.");
			auto& file = vault.ById(id);
			s.needs |= file.Needs();
			if (s.action == "import_from_vault")
			{
				if (SourceCode(file.name)) s.needs |= Access::Code;
				s.approval = "Move " + file.name + " to the Library? Scripts and shaders may compile.";
			}
			plan.required |= s.needs;
		}
	}

	Json Chats::FileAction(Conversation& chat, const Step& step)
	{
		auto& turn = chat.turns.back();
		auto& a = step.args;
		if (step.action == "deliver_file")
		{
			auto bytes = a.contains("base64") ? Unbase64(a.at("base64").get<std::string>()) : a.at("text").get<std::string>();
			auto& item = Deliver(chat, turn, a.at("name"), bytes);
			chat.access.generated.insert(item.id);
			return {{"id", item.id}, {"name", item.name}};
		}
		if (step.action == "read_attachment" || step.action == "import_from_vault")
		{
			auto id = a.at("id").get<std::string>();
			if (!chat.CanRead(id, ai.GetPermissions() | turn.plan.once)) throw std::runtime_error("Attach this file first.");
			if (step.action == "import_from_vault") Transfer(id, a.at("path"));
			else
			{
				turn.requested.push_back(id);
				turn.plan.followUp = true;
			}
			return vault.ById(id).name;
		}
		return editor.execute(step);
	}
}
