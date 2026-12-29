#pragma once
#include "EmberVault.h"
#include <chrono>
#include <map>
#include <set>

namespace Ember
{
	struct Skill
	{
		std::string name, title, description, revision;
		std::map<std::string, std::string> files;
		bool bundled = false, enabled = true, automatic = false, trusted = false, scripts = false;
		bool Available() const { return enabled && trusted; }
		const std::string& Instructions() const { return files.at("SKILL.md"); }
	};

	using SkillPins = std::map<std::string, std::pair<std::string, std::string>>;
	std::set<std::string> SkillNames(std::string_view text, bool allowAt);
	Skill InspectSkill(const fs::path& folder);

	std::string ModelSelection(const Profile& value);

	struct WorkerRoleSettings
	{
		bool enabled = true;
		std::string profile, selection, effort;
		void Select(const Profile* value);
		bool Matches(const Profile& value) const;
	};

	class Skills
	{
	public:
		std::map<std::string, Skill> entries;
		std::set<std::string> defaults;
		std::string error, projectError, agents;
		bool projectTrusted = false, textOnly = false;
		int concurrency = 3;
		bool automaticDelegation = true, showMiniEmbers = true, taskAnimations = true;
		WorkerRoleSettings developer, researcher, reviewer;
		const WorkerRoleSettings* Role(std::string_view role) const;
		bool RoleEnabled(std::string_view role) const;
		Json WorkerSettings(bool practice) const;
		void Open(const fs::path& prefs, const fs::path& bundled);
		void SetProject(const fs::path& root);
		void Refresh(bool force = false);
		void ReadProject();
		void Save();
		void Install(const Skill& skill, bool replace);
		void Remove(const std::string& name);
		void Trust(const Skill& skill);
		void TrustProject(const std::string& reviewed);
		void SaveProject(const std::string& original, const std::string& content);
		Skill Pinned(const std::string& name, const std::string& revision) const;
		fs::path Folder(const Skill& skill) const;
		std::string Unavailable(const SkillPins& pins) const;

	private:
		fs::path directory, bundled, project;
		Json settings = Json::object();
		std::chrono::steady_clock::time_point next;
		std::string revision;
		std::shared_ptr<void> bundledWatch, userWatch;
		void Scan();
		void ReadWorkerSettings();
	};
}
