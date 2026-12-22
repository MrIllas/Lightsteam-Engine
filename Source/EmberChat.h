#pragma once
#include "ModuleAI.h"
#include "EmberVault.h"
#include <chrono>
#include <ctime>
#include <list>

namespace Docs { class Manual; }
namespace Ember
{
    struct Screenshot
    {
        Attachment image;
        Permissions source=0;
        bool save=false;
        std::string window, file;
        uint64_t captureId = 0;
    };

    struct Objective
    {
        std::string label, status, evidence;
        size_t result = 0, lastAction = 0;
    };

    struct Checklist
    {
        enum State { Running, Waiting, Paused, Complete, Cancelled } state = Running;
        std::string title, notes, reason, scenePath;
        uint64_t generation = 0;
        bool sceneBound = false, redirect = false;
        std::vector<Objective> items;
        size_t first = 0;
        Permissions required = 0;
        int runRequests = 0, requests = 0;
        uint64_t tokens = 0, elapsedMs = 0;
        bool partial = false, collapsed = false;
        std::chrono::steady_clock::time_point started;
        std::string queued;
        FileIds queuedFiles;

        size_t done() const;
        uint64_t duration() const;
        std::string totals() const;
        void setState(State value, std::string message = {});
    };

    struct Research
    {
        size_t step = 0;
        std::string assignment, status = "Queued", findings;
        int elapsedMs = 0;
        uint64_t tokens = 0;
        Job job;
        std::chrono::steady_clock::time_point started;
    };

    using Mentions = std::map<std::string,std::pair<std::string,std::string>>;

    struct Turn
    {
        Exchange messages;
        std::string error;
        std::string modelName, effort;
        std::time_t sent = 0;
        std::chrono::steady_clock::time_point started;
        int elapsedMs = -1;
        std::optional<int> firstTextMs;
        ResponseUsage usage;
        Plan plan;
        FileIds attached, generated, requested;
        std::optional<ImageOptions> image;
        bool interrupted = false;
        std::vector<Screenshot> screenshots;
        bool repeatedCapturesOnly=false;
        bool localCapture = false;
        int requests = 0;
        bool partial = false, continuation = false;
        bool queuedForEditor = false;
        std::string progress;
        std::optional<Checklist> archived;
        std::vector<std::string> docs;
        SkillPins skills;
        std::set<std::string> excluded;
        std::vector<Research> research;
        std::string skillWarning;
        void stopResearch();

        std::string summary() const;
        std::string details() const;
    };

    std::string tokenCount(uint64_t value);

    // Never serialized or copied to another conversation.
    struct TaskAccess
    {
        std::set<std::string> grants, denied, generated;
        std::map<std::string,std::string> drafts;
        std::set<std::string> objects, components, scripts;
        std::string scene;
        bool ownsSceneChanges = false;
    };

    // The profile, server and model form a history boundary.
    struct Conversation
    {
        int id = 0;
        std::string profile, endpoint, model;
        Provider provider = Provider::OpenAI;
        std::string title, draft;
        Mentions mentions;
        bool addSkill = false;
        bool pinned = false;
        std::vector<Turn> turns;
        Job job;
        uint64_t elapsedMs = 0;
        std::optional<uint64_t> tokens, lastContext;
        bool partialUsage = false;
        FileIds attached;
        std::optional<ImageOptions> image;
        std::vector<Screenshot> recentCaptures;
        std::optional<Checklist> task;
        TaskAccess access;
        bool waiting() const;
        bool references(const std::string& id) const;
        bool canRead(const std::string& id, Permissions allowed) const;

        bool matches(const Profile* active) const;
        bool busy() const { return job || (!turns.empty() && turns.back().plan.pending() && turns.back().error.empty()); }
        const char* label() const { return title.empty() ? "New chat" : title.c_str(); }
    };

    class Chats
    {
    public:
        explicit Chats(ModuleAI& module) : ai(module) { sync(); }
        Conversation& current() { return threads.front(); }
        const std::list<Conversation>& all() const { return threads; }
        Conversation* find(int id);
        void sync();
        void create();
        void select(int id);
        void remove(int id,bool removeFiles=false);
        Vault vault;
        void openVault(const fs::path& project);
        bool saveVault();
        void branch(int id);
        void transfer(const std::string& id,const std::string& target);
        void attach(const fs::path& source);
        File& deliver(Conversation& chat,Turn& turn,const std::string& name,const std::string& bytes);
        void quote(const std::string& text, bool side);
        bool send(bool retry = false);
        bool canCaptureLocally() const;
        Executor editor;
        const Docs::Manual* manual = nullptr;
        void grant(bool persist);
        void dismiss();
        void approve(bool allow, bool forTask = false);
        Json manage(const Step& step);
        void stop();
        void resume();
        void cancelTask();
        const char* unavailable() const;

    private:
        void selectActive();
        bool checkAccess(Conversation& chat);
        void request(Conversation& chat);
        Job dispatch(Conversation& chat,Request request);
        Job correct(Conversation& chat,Request& request,const std::string& reason,unsigned status);
        void recovered(const Conversation& chat,const Request& request);
        void advance(Conversation& chat);
        bool authorize(Conversation& chat, Step& step);
        void reject(Conversation& chat, Step& step);
        void instructionsFor(Request& request,Turn& turn,bool child);
        void skillAction(Turn& turn,Step& step);
        bool investigate(Conversation& chat,Step& step);
        void addReferences(Request& request,Conversation& chat);
        void taskTurn(Conversation& chat, bool resume);
        void archive(Conversation& chat, Checklist::State state);
        void updateTask(Conversation& chat, const Json& update, bool hasActions);
        void recordAction(Conversation& chat, const Step& step);
        void followUp(Conversation& chat);
        bool editorAvailable(const Conversation& chat);
        int editorOwner = 0, playOwner = 0;
        bool capture(Conversation& chat,Step& step);
        bool planCapture(const Conversation& chat,std::string_view prompt,Plan& plan) const;
        void finishCaptures(Conversation& chat);
        void cancel(Conversation& chat, const std::string& reason);
        ModuleAI& ai;
        std::list<Conversation> threads;
        int nextId = 1;
        uint64_t nextCapture = 1;
        std::chrono::steady_clock::time_point nextSave;
        void validateFiles(Conversation& chat,size_t first);
        Json fileAction(Conversation& chat,const Step& step);
    };

    Tool checklistTool();
    void prepareContext(Request& request, const Conversation& chat, const Profile& profile);
    Json saveChecklist(const Checklist& task);
    Checklist readChecklist(const Json& data);
}
