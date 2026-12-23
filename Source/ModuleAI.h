#pragma once
#include "Module.h"
#include "Ember.h"
#include "EmberSkills.h"
#include "EmberWindows.h"
#include "EmberApprovals.h"
#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>

class ModuleAI;

namespace Ember
{
    inline constexpr auto cancelled = "Request cancelled.";
    // Called on the editor thread with sanitized diagnostics only.
    void reportFailure(const char* action, const std::string& reason, const char* provider = nullptr,
                       std::string_view model = {}, LOG_TYPE level = LOG_TYPE::ERRO);

    // Hold a Job while interested in the result. Dropping it never blocks the editor.
    class Operation
    {
    public:
        void cancel() { stop.request_stop(); }
        Request takeRequest() { return std::move(original); } // Editor thread, after done().
        bool done() const { return complete.load(); }
        std::string takeText();
        const Result& result() const; // Read after done().

    private:
        friend class ::ModuleAI;
        std::stop_source stop;
        std::atomic_bool complete = false;
        std::mutex mutex;
        std::string pending;
        Result response;
        Request original;
    };

    using Job = std::shared_ptr<Operation>;
}

// Editor thread only. Workers receive snapshots, never scene or UI pointers.
class ModuleAI final : public Module
{
public:
    explicit ModuleAI(Application* app, std::filesystem::path preferences = {});
    ~ModuleAI() override;
    bool Init() override;
    UpdateStatus Update() override;
    bool CleanUp() override;

    Ember::Skills skills;
    bool enabled() const { return settings.enabled; }
    Ember::Permissions permissions() const { return settings.permissions; }
    std::string setPermissions(Ember::Permissions value);
    const Ember::Approvals& approvals() const { return settings.approvals; }
    std::string setApprovals(Ember::Approvals value);
    Ember::Verbosity verbosity() const { return settings.verbosity; }
    std::string setVerbosity(Ember::Verbosity value);
    bool automaticCompilation() const { return settings.automaticCompilation; }
    std::string setAutomaticCompilation(bool value);
    int correctionLimit() const { return settings.correctionLimit; }
    std::string setCorrectionLimit(int value);
    int requestLimit() const { return settings.requestLimit; } // 0 is unlimited
    bool requestsLeft(int used) const { return !settings.requestLimit || used < settings.requestLimit; }
    std::string setRequestLimit(int value);
    const Ember::ImageOptions& images() const { return settings.images; }
    std::string setImages(Ember::ImageOptions options);
    const std::vector<Ember::Profile>& profiles() const { return settings.profiles; }
    const Ember::Profile* active() const;
    const std::string& warning() const { return status; }
    std::string enable(bool value);
    std::string select(const std::string& id);
    std::string save(Ember::Profile& draft, const std::string& newKey, bool clearKey, bool activate = false);
    void rememberModels(const Ember::Profile& source, std::shared_ptr<const Ember::Models> models);
    std::string remove(const std::string& id);
    Ember::Usage usage(Ember::Provider provider, const std::string& model) const;

    Ember::Job test(const Ember::Profile& draft, const std::string& newKey = {}, bool clearKey = false);
    Ember::Job discover(const Ember::Profile& profile);
    Ember::Job generate(Ember::Request request);

private:
    enum class Task { Generation, ConnectionTest, Discovery };
    struct Settings
    {
        bool enabled = false;
        std::string active;
        std::vector<Ember::Profile> profiles;
        Ember::Permissions permissions = Ember::Access::defaults;
        Ember::ImageOptions images;
        bool automaticCompilation = false;
        int requestLimit = 100, correctionLimit = 3;
        Ember::Approvals approvals;
        Ember::Verbosity verbosity = Ember::Verbosity::Compact;
    } settings;
    struct Worker
    {
        const char* action;
        Ember::Provider provider;
        std::string model;
        Ember::Job job;
        std::jthread thread;
    };
    std::vector<Worker> workers;
    std::filesystem::path directory;
    std::string status, revision;
    using Totals = std::map<std::string, std::map<std::string, Ember::Usage>>;
    Totals totals;
    const Ember::Profile* find(const std::string& id) const;
    std::string commit(Settings next, const Ember::Profile* changed = nullptr,
                       const std::string& newKey = {}, bool clearKey = false);
    void recordUsage(const Worker& worker);
    void finish(const Worker& worker);
    Ember::Job start(Task task, const Ember::Profile* profile, const std::string& newKey,
                     bool clearKey, std::optional<Ember::Request> request);
};
