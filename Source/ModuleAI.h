#pragma once
#include "Module.h"
#include "Ember.h"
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
                       std::string_view model = {});

    // Hold a Job while interested in the result. Dropping it never blocks the editor.
    class Operation
    {
    public:
        void cancel() { stop.request_stop(); }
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

    bool enabled() const { return settings.enabled; }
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
