#pragma once
#include "ModuleAI.h"
#include <chrono>
#include <ctime>
#include <list>

namespace Ember
{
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

        std::string summary() const;
        std::string details() const;
    };

    std::string tokenCount(uint64_t value);

    // Session state only. The profile, server and model form a hard history boundary.
    struct Conversation
    {
        int id = 0;
        std::string profile, endpoint, model;
        Provider provider = Provider::OpenAI;
        std::string title, draft;
        bool pinned = false;
        std::vector<Turn> turns;
        Job job;
        uint64_t elapsedMs = 0;
        std::optional<uint64_t> tokens, lastContext;
        bool partialUsage = false;

        bool matches(const Profile* active) const;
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
        void remove(int id);
        void quote(const std::string& text, bool side);
        bool send(bool retry = false);
        void stop();
        const char* unavailable() const;

    private:
        ModuleAI& ai;
        std::list<Conversation> threads;
        int nextId = 1;
    };
}
