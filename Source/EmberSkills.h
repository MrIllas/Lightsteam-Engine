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
        std::map<std::string,std::string> files;
        bool bundled = false, enabled = true, automatic = false, trusted = false, scripts = false;
        bool available() const { return enabled && trusted; }
        const std::string& instructions() const { return files.at("SKILL.md"); }
    };

    using SkillPins = std::map<std::string,std::pair<std::string,std::string>>;
    std::set<std::string> skillNames(std::string_view text, bool allowAt);
    Skill inspectSkill(const fs::path& folder);

    class Skills
    {
    public:
        std::map<std::string,Skill> entries;
        std::set<std::string> defaults;
        std::string error, projectError, agents;
        bool projectTrusted = false, textOnly = false;
        int concurrency = 3;
        void open(const fs::path& prefs, const fs::path& bundled);
        void setProject(const fs::path& root);
        void refresh(bool force = false);
        void readProject();
        void save();
        void install(const Skill& skill, bool replace);
        void remove(const std::string& name);
        void trust(const Skill& skill);
        void trustProject(const std::string& reviewed);
        void saveProject(const std::string& original, const std::string& content);
        Skill pinned(const std::string& name, const std::string& revision) const;
        fs::path folder(const Skill& skill) const;
        std::string unavailable(const SkillPins& pins) const;
    private:
        fs::path directory, bundled, project;
        Json settings = Json::object();
        std::chrono::steady_clock::time_point next;
        std::string revision;
        std::shared_ptr<void> bundledWatch, userWatch;
        void scan();
    };
}
