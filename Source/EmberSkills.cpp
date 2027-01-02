#include "EmberSkills.h"
#include "GameConfig.h"
#include <Windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <fstream>
#include <sstream>

#pragma comment(lib, "bcrypt.lib")

namespace Ember
{
	void SaveSkillSettings(const fs::path& path, const std::string& data, std::string& revision);
	namespace
	{
		bool Changed(std::shared_ptr<void>& watch, const fs::path& path)
		{
			if (watch && WaitForSingleObject(watch.get(), 0) == WAIT_TIMEOUT)
				return false;
			if (watch && FindNextChangeNotification(watch.get()))
				return true;
			watch.reset();
			HANDLE handle = FindFirstChangeNotificationW(path.c_str(), TRUE,
				FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
			if (handle != INVALID_HANDLE_VALUE)
				watch = {handle, FindCloseChangeNotification};
			return true;
		}

		std::string Digest(const std::string& data)
		{
			unsigned char bytes[32];
			if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)data.data(), ULONG(data.size()), bytes, sizeof(bytes)) < 0)
			{
				throw std::runtime_error("Cannot verify content.");
			}
			std::string result;
			constexpr char hex[] = "0123456789abcdef";
			for (unsigned char byte : bytes)
			{
				result += hex[byte >> 4];
				result += hex[byte & 15];
			}
			return result;
		}

		bool Slug(char c)
		{
			return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
		}

		void CheckPath(const fs::path& path)
		{
			DWORD flags = GetFileAttributesW(path.c_str());
			if (flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT))
			{
				throw std::runtime_error("Missing or linked files are unsupported.");
			}
		}

		std::string ReadBounded(const fs::path& path, size_t limit)
		{
			CheckPath(path);
			if (!fs::is_regular_file(path) || fs::file_size(path) > limit || fs::hard_link_count(path) > 1)
			{
				throw std::runtime_error("File is too large or linked.");
			}
			return GameFiles::Read(path);
		}

		void ValidateText(const std::string& value)
		{
			if (value.size() > 65536 || value.contains('\0') || SensitiveText(value))
			{
				throw std::runtime_error("Use text up to 64 KiB without credentials.");
			}
			(void)Json(value).dump();
		}

		std::string Trim(std::string text)
		{
			text.erase(0, text.find_first_not_of(" \t\r"));
			text.erase(text.find_last_not_of(" \t\r") + 1);
			if (text.size() > 1 && (text.front() == '"' || text.front() == '\'') && text.back() == text.front())
			{
				return text.substr(1, text.size() - 2);
			}
			return text;
		}

		void CopyPackage(const Skill& item, const fs::path& dest)
		{
			fs::create_directories(dest);
			CheckPath(dest);
			for (const std::pair<const std::string, std::string>& fileEntry : item.files)
			{
				const std::string& file = fileEntry.first;
				const std::string& bytes = fileEntry.second;
				GameFiles::Write(dest / Native(file), bytes);
			}
		}
	}

	std::set<std::string> SkillNames(std::string_view text, bool allowAt)
	{
		std::set<std::string> names;
		for (size_t i = 0; i < text.size(); ++i)
		{
			if (text[i] != '$' && !(allowAt && text[i] == '@'))
				continue;
			if (i && (std::isalnum((unsigned char)text[i - 1]) || text[i - 1] == '_' || text[i - 1] == '\\'))
				continue;
			size_t end = i + 1;
			while (end < text.size() && Slug(text[end]))
			{
				++end;
			}
			if (end > i + 1 && text[i + 1] >= 'a' && text[i + 1] <= 'z' && (end == text.size() || text[end] != '_'))
			{
				names.emplace(text.substr(i + 1, end - i - 1));
			}
			i = end - 1;
		}
		return names;
	}

	Skill InspectSkill(const fs::path& folder)
	{
		CheckPath(folder);
		Skill item;
		size_t left = 8 * 1024 * 1024;
		int count = 0;
		for (const std::filesystem::directory_entry& e : fs::recursive_directory_iterator(folder))
		{
			CheckPath(e.path());
			std::string file = Utf8(e.path().filename());
			if (++count > 256 || file.starts_with('.') || !ValidFileName(file) || Extension(file) == ".pem" || Extension(file) == ".key")
			{
				throw std::runtime_error("Use up to 256 entries without hidden or private files.");
			}
			if (e.is_directory())
				continue;
			std::string path = Utf8(e.path().lexically_relative(folder));
			std::string data = ReadBounded(e.path(), (std::min)(left, size_t(4 * 1024 * 1024)));
			left -= data.size();
			if (path.starts_with("scripts/") || Extension(file) == ".py" || Extension(file) == ".ps1" || Extension(file) == ".sh")
			{
				item.scripts = true;
			}
			item.files.emplace(path, std::move(data));
		}
		if (!item.files.contains("SKILL.md"))
			throw std::runtime_error("Choose a folder containing SKILL.md.");
		ValidateText(item.Instructions());
		std::istringstream input(item.Instructions());
		std::string line, signature;
		if (item.Instructions().starts_with("\xef\xbb\xbf"))
			input.seekg(3);
		if (!std::getline(input, line) || Trim(line) != "---")
			throw std::runtime_error("Missing SKILL.md front matter.");
		bool multiline = false, closed = false;
		while (std::getline(input, line))
		{
			if (Trim(line) == "---")
			{
				closed = true;
				break;
			}
			if (multiline && line.starts_with(' '))
			{
				item.description += " " + Trim(line);
				continue;
			}
			multiline = false;
			if (line.starts_with("name:"))
				item.name = Trim(line.substr(5));
			if (line.starts_with("description:"))
			{
				item.description = Trim(line.substr(12));
				if (item.description.starts_with('|') || item.description.starts_with('>'))
				{
					multiline = true;
					item.description.clear();
				}
			}
		}
		item.description = Trim(item.description);
		if (!closed || item.name.empty() || item.name.size() > 64 || !std::ranges::all_of(item.name, Slug) || !ValidFileName(item.name) ||
			item.name.front() < 'a' || item.name.ends_with('-') || item.name.contains("--") || item.description.empty() ||
			item.description.size() > 2048 || !(input >> std::ws) || input.eof())
		{
			throw std::runtime_error("SKILL.md needs a lowercase hyphenated name, description and instructions.");
		}
		item.title = item.name;
		if (std::map<std::string, std::string>::iterator meta = item.files.find("agents/openai.yaml"); meta != item.files.end())
		{
			std::istringstream yaml(meta->second);
			while (std::getline(yaml, line))
			{
				if (Trim(line).starts_with("display_name:"))
					item.title = Trim(Trim(line).substr(13));
			}
			ValidateText(item.title);
		}
		for (std::pair<const std::string, std::string>& pathEntry : item.files)
		{
			const std::string& path = pathEntry.first;
			std::string& data = pathEntry.second;
			signature += std::to_string(path.size()) + ":" + path + Digest(data);
		}
		item.revision = Digest(signature);
		return item;
	}

	// Editing a saved connection can change its account or billing mode without changing the ID.
	std::string ModelSelection(const Profile& value)
	{
		return Digest(Json::array({value.id, ProviderName(value.provider), value.model, value.endpoint, value.chatGPTAccount}).dump());
	}

	void WorkerRoleSettings::Select(const Profile* value)
	{
		profile = value ? value->id : "";
		selection = value ? ModelSelection(*value) : "";
		effort.clear();
	}

	bool WorkerRoleSettings::Matches(const Profile& value) const
	{
		if (profile.empty())
			return selection.empty();
		return profile == value.id && selection == ModelSelection(value);
	}

	const WorkerRoleSettings* Skills::Role(std::string_view role) const
	{
		if (role == "animator")
			return &animator;
		if (role == "developer" || role == "development")
			return &developer;
		if (role == "researcher" || role == "research")
			return &researcher;
		if (role == "reviewer" || role == "review")
			return &reviewer;
		return nullptr;
	}

	bool Skills::RoleEnabled(std::string_view role) const
	{
		const Ember::WorkerRoleSettings* options = Role(role);
		return options && options->enabled && concurrency > 0 && !textOnly;
	}

	Json Skills::WorkerSettings(bool practice) const
	{
		auto save = [practice](const WorkerRoleSettings& role)
		{
			Json item = {{"enabled", role.enabled}};
			if (!practice)
			{
				item["profile"] = role.profile;
				item["selection"] = role.selection;
				item["effort"] = role.effort;
			}
			return item;
		};
		Json data = {
			{"automatic", automaticDelegation}, {"developer", save(developer)}, {"animator", save(animator)}, {"researcher", save(researcher)}, {"reviewer", save(reviewer)}};
		if (!practice)
		{
			data["miniEmbers"] = showMiniEmbers;
			data["animations"] = taskAnimations;
		}
		return data;
	}

	void Skills::ReadWorkerSettings()
	{
		const nlohmann::json data = settings.value("subagents", Json::object());
		automaticDelegation = data.value("automatic", true);
		showMiniEmbers = data.value("miniEmbers", true);
		taskAnimations = data.value("animations", true);
		auto load = [&data](const char* key, WorkerRoleSettings& role)
		{
			const nlohmann::json item = data.value(key, Json::object());
			role.enabled = item.value("enabled", true);
			role.profile = item.value("profile", "");
			role.selection = item.value("selection", "");
			role.effort = item.value("effort", "");
		};
		load("developer", developer);
		load("animator", animator);
		load("researcher", researcher);
		load("reviewer", reviewer);
		concurrency = std::clamp(settings.value("concurrency", 3), 0, 16);
	}

	void Skills::Open(const fs::path& prefs, const fs::path& source)
	try
	{
		directory = prefs;
		bundled = source;
		settings = Json::object();
		entries.clear();
		defaults.clear();
		revision.clear();
		bundledWatch.reset();
		userWatch.reset();
		ReadWorkerSettings();
		textOnly = false;
		fs::create_directories(directory / "skills");
		Refresh(true);
	}
	catch (...)
	{
		error = "Could not open skills.json.";
	}

	fs::path Skills::Folder(const Skill& item) const
	{
		return (item.bundled ? bundled : directory / "skills") / Native(item.name);
	}

	void Skills::Scan()
	{
		error.clear();
		entries.clear();
		defaults.clear();
		for (bool builtin : {true, false})
		{
			std::filesystem::path root = builtin ? bundled : directory / "skills";
			if (!fs::exists(root))
				continue;
			CheckPath(root);
			for (const std::filesystem::directory_entry& e : fs::directory_iterator(root))
			{
				if (!e.is_directory())
					continue;
				std::string name = Utf8(e.path().filename());
				try
				{
					Ember::Skill item = InspectSkill(e.path());
					if (item.name != name)
						throw std::runtime_error("Folder and skill names differ.");
					item.bundled = builtin;
					if (builtin)
						defaults.insert(name);
					nlohmann::json& config = settings["skills"][name];
					if (config.is_null())
						config = Json::object();
					item.enabled = config.value("enabled", true);
					item.automatic = config.value("automatic", false);
					if (builtin && !config.contains("original"))
					{
						config["original"] = item.revision;
						Trust(item);
					}
					item.trusted = config.value(builtin ? "original" : "approved", "") == item.revision;
					entries[name] = std::move(item);
				}
				catch (const std::exception& ex)
				{
					if (!builtin)
						entries.erase(name);
					error += name + " - " + ex.what() + "\n";
				}
			}
		}
	}

	void Skills::Refresh(bool force)
	{
		std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
		if (!force && now < next)
			return;
		next = now + std::chrono::seconds(2);
		if (!directory.empty())
		{
			try
			{
				std::filesystem::path path = directory / "skills.json";
				std::string latest = fs::exists(path) ? GameFiles::Read(path) : std::string{};
				if (latest != revision)
				{
					// Settings that cannot be read must not start workers.
					concurrency = 0;
					settings = latest.empty() ? Json::object() : Json::parse(latest);
					ReadWorkerSettings();
					textOnly = settings.value("textOnly", false);
					revision = std::move(latest);
					force = true;
				}
				bool engineChanged = Changed(bundledWatch, bundled);
				bool importedChanged = Changed(userWatch, directory / "skills");
				if (force || engineChanged || importedChanged)
					Scan();
			}
			catch (...)
			{
				// Keep the last valid settings and read them again on the next refresh.
				revision.clear();
				error = "Cannot refresh skill folders or skills.json.";
			}
		}
		ReadProject();
	}

	void Skills::Save()
	{
		if (directory.empty())
			throw std::runtime_error("Preferences unavailable.");
		settings["concurrency"] = concurrency;
		settings["subagents"] = WorkerSettings(false);
		settings["textOnly"] = textOnly;
		for (std::pair<const std::string, Ember::Skill>& nameEntry : entries)
		{
			const std::string& name = nameEntry.first;
			Ember::Skill& item = nameEntry.second;
			nlohmann::json& config = settings["skills"][name];
			config["enabled"] = item.enabled;
			config["automatic"] = item.automatic;
		}
		fs::create_directories(directory);
		SaveSkillSettings(directory / "skills.json", settings.dump(2), revision);
	}

	void Skills::Trust(const Skill& item)
	{
		std::filesystem::path cache = directory / "skill-versions" / item.revision;
		if (!fs::exists(cache))
			CopyPackage(item, cache);
		if (InspectSkill(cache).revision != item.revision)
			throw std::runtime_error("Skill snapshot is damaged.");
		nlohmann::json& config = settings["skills"][item.name];
		config[item.bundled ? "original" : "approved"] = item.revision;
		config["versions"][item.revision] = true;
		Save();
	}

	Skill Skills::Pinned(const std::string& name, const std::string& revision) const
	{
		if (!entries.contains(name) || !entries.at(name).enabled || revision.size() != 64 ||
			revision.find_first_not_of("0123456789abcdef") != revision.npos ||
			!settings.at("skills").at(name).at("versions").contains(revision))
		{
			throw std::runtime_error("Review or remove $" + name + " to continue.");
		}
		const Ember::Skill& item = entries.at(name);
		if (item.revision == revision && item.trusted)
			return item;
		Ember::Skill snapshot = InspectSkill(directory / "skill-versions" / revision);
		if (snapshot.name != name || snapshot.revision != revision)
			throw std::runtime_error("Skill version unavailable.");
		return snapshot;
	}

	std::string Skills::Unavailable(const SkillPins& pins) const
	{
		for (const std::pair<const std::string, std::pair<std::string, std::string>>& nameEntry : pins)
		{
			const std::string& name = nameEntry.first;
			if (!entries.contains(name) || !entries.at(name).enabled)
			{
				return "Enable or remove $" + name + " to continue.";
			}
		}
		return {};
	}

	void Skills::Install(const Skill& item, bool replace)
	{
		std::filesystem::path root = directory / "skills";
		std::filesystem::path dest = root / Native(item.name);
		if (!replace && (entries.contains(item.name) || fs::exists(dest)))
			throw std::runtime_error("Confirm replacement first.");
		fs::create_directories(root);
		CheckPath(root);
		std::filesystem::path stage = directory / ("skill-import-" + item.revision);
		if (fs::exists(stage))
			throw std::runtime_error("An unfinished import exists.");
		CopyPackage(item, stage);
		Ember::Skill checked = InspectSkill(stage);
		if (checked.name != item.name || checked.revision != item.revision)
			throw std::runtime_error("Skill changed during import.");
		if (fs::exists(dest))
			Remove(item.name);
		fs::rename(stage, dest);
		Trust(checked);
		Refresh(true);
	}

	void Skills::Remove(const std::string& name)
	{
		Ember::Skill& item = entries.at(name);
		if (item.bundled)
			throw std::runtime_error("Engine defaults are protected.");
		std::filesystem::path archive = directory / "removed-skills";
		fs::create_directories(archive);
		CheckPath(archive);
		fs::rename(Folder(item), archive / (name + "-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count())));
		settings["skills"][name].erase("approved");
		Save();
		Refresh(true);
	}

	void Skills::SetProject(const fs::path& root)
	{
		project = root / "AGENTS.md";
		ReadProject();
	}

	void Skills::ReadProject()
	try
	{
		projectTrusted = false;
		agents.clear();
		projectError.clear();
		if (project.empty())
			return;
		if (!fs::exists(project))
		{
			HANDLE file = CreateFileW(project.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file != INVALID_HANDLE_VALUE)
				CloseHandle(file);
		}
		std::string content = ReadBounded(project, 65536);
		ValidateText(content);
		agents = std::move(content);
		nlohmann::json& approved = settings["projects"][Utf8(project)];
		projectTrusted = agents.empty() || approved == Digest(agents);
	}
	catch (...)
	{
		projectError = "Cannot read AGENTS.md. Check access, links, credentials and the 64 KiB limit.";
	}

	void Skills::TrustProject(const std::string& reviewed)
	{
		ReadProject();
		if (!projectError.empty() || reviewed != agents)
			throw std::runtime_error("AGENTS.md changed. Review it again.");
		settings["projects"][Utf8(project)] = Digest(agents);
		Save();
		projectTrusted = true;
	}

	void Skills::SaveProject(const std::string& original, const std::string& content)
	{
		ValidateText(content);
		ReadProject();
		if (!projectError.empty() || agents != original)
			throw std::runtime_error("AGENTS.md changed on disk. Your draft was preserved.");
		GameFiles::Replace(project, content);
		TrustProject(content);
	}
}

namespace Ember
{
	bool Skill::Available() const
	{
		return enabled && trusted;
	}

	const std::string& Skill::Instructions() const
	{
		return files.at("SKILL.md");
	}
}
