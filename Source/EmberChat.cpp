#include "EmberChat.h"
#include "EmberProtocol.h"
#include <algorithm>
#include <format>
#include <utility>

namespace Ember
{
    namespace
    {
        constexpr auto instructions =
            "You are Ember, Lightsteam Engine's AI assistant. You specialize in game development "
            "and can also discuss other topics. You can only see this text conversation. "
            "You cannot inspect the user's project, access files, run commands or modify the engine. "
            "Never claim to have performed those actions.";

        std::string firstLine(const std::string& text)
        {
            const auto start = text.find_first_not_of(" \t\r\n");
            auto title = text.substr(start, text.find_first_of("\r\n", start) - start);
            if (title.size() > 80) {
                size_t end = 80;
                while ((title[end] & 0xC0) == 0x80) --end; // Keep UTF-8 code points intact.
                title.resize(end);
            }
            return title;
        }
    }

    std::string tokenCount(uint64_t value)
    {
        std::string text = std::to_string(value);
        for (int i = int(text.size()) - 3; i > 0; i -= 3) text.insert(i, ",");
        return text;
    }

    std::string Turn::summary() const
    {
        if (elapsedMs < 0) return {};
        auto text = std::format("{:.1f}s", elapsedMs / 1000.);
        if (auto total = usage.total()) text += " | " + tokenCount(*total) + " tokens";
        else if (usage.output) text += " | " + tokenCount(*usage.output) + " output tokens";
        else if (usage.input) text += " | " + tokenCount(*usage.input) + " input tokens";
        if (usage.output && elapsedMs > 0) text += std::format(" | {:.1f} tok/s", *usage.output * 1000. / elapsedMs);
        return text;
    }

    std::string Turn::details() const
    {
        std::string text = modelName;
        if (!effort.empty()) text += " | " + effort;
        std::tm localTime{};
        char stamp[32]{};
        if (sent && !localtime_s(&localTime, &sent) && std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &localTime))
            text += std::string("\nSent  ") + stamp;
        text += std::format("\nResponse time  {:.3f}s", elapsedMs / 1000.);
        if (firstTextMs) text += std::format("\nFirst visible token  {:.3f}s", *firstTextMs / 1000.);
        if (usage.input) text += "\nInput tokens  " + tokenCount(*usage.input);
        if (usage.cached) text += "\n  Cached  " + tokenCount(*usage.cached);
        if (usage.output) text += "\nOutput tokens  " + tokenCount(*usage.output);
        if (usage.reasoning) text += "\n  Reasoning  " + tokenCount(*usage.reasoning);
        if (usage.output && elapsedMs > 0)
            text += std::format("\nAverage output  {:.1f} tok/s", *usage.output * 1000. / elapsedMs);
        return text;
    }

    bool Conversation::matches(const Profile* active) const
    {
        if (!active) return profile.empty();
        return profile == active->id && provider == active->provider &&
            endpoint == active->endpoint && model == active->model;
    }

    const char* Chats::unavailable() const
    {
        if (!ai.enabled()) return "Enable Ember in Configuration to start chatting.";
        const auto* p = ai.active();
        if (!p) return "Choose an active profile in Configuration.";
        if (!local(p->provider) && !p->hasKey) return "Add an API key to the active profile.";
        if (p->model.empty()) return "Choose a model for the active profile.";
        return nullptr;
    }

    void Chats::sync()
    {
        for (auto& chat : threads) {
            if (!chat.job) continue;
            auto& turn = chat.turns.back();
            if (chat.job->done()) {
                const auto& result = chat.job->result();
                turn.messages.assistant = result.text;
                turn.error = result.error;
                turn.elapsedMs = result.elapsedMs;
                turn.firstTextMs = result.firstTextMs;
                turn.usage = result.usage;
                if (turn.error.empty() && !result.calls.empty()) {
                    turn.error = "Ember chat does not run tools.";
                    reportFailure("Generation", turn.error, providerName(chat.provider), chat.model);
                }
                if (!turn.error.empty() && turn.error != cancelled)
                    turn.error = "Generation failed. See Console for details.";
                // Retries still consume time and tokens. Only successful exchanges
                // remain in history, so context tracks the last successful request.
                chat.elapsedMs += turn.elapsedMs;
                auto total = turn.usage.total();
                if (total) chat.tokens = chat.tokens.value_or(0) + *total;
                else chat.partialUsage = true;
                if (turn.error.empty()) chat.lastContext = total;
                chat.job.reset();
            } else {
                turn.messages.assistant += chat.job->takeText();
            }
        }

        // Most recently opened conversation for each destination comes first.
        auto selected = std::ranges::find_if(threads, [&](const auto& chat) { return chat.matches(ai.active()); });
        if (selected == threads.end()) create();
        else if (selected != threads.begin()) threads.splice(threads.begin(), threads, selected);
    }

    void Chats::create()
    {
        auto& chat = threads.emplace_front();
        chat.id = nextId++;
        if (const auto* p = ai.active()) {
            chat.profile = p->id;
            chat.provider = p->provider;
            chat.endpoint = p->endpoint;
            chat.model = p->model;
        }
    }

    Conversation* Chats::find(int id)
    {
        auto it = std::ranges::find(threads, id, &Conversation::id);
        return it != threads.end() && it->matches(ai.active()) ? &*it : nullptr;
    }

    void Chats::select(int id)
    {
        auto it = std::ranges::find(threads, id, &Conversation::id);
        if (it != threads.end() && it->matches(ai.active())) threads.splice(threads.begin(), threads, it);
    }

    void Chats::remove(int id)
    {
        auto it = std::ranges::find(threads, id, &Conversation::id);
        if (it == threads.end() || !it->matches(ai.active())) return;
        if (it->job) it->job->cancel();
        threads.erase(it);
        sync();
    }

    void Chats::quote(const std::string& text, bool side)
    {
        if (text.empty() || !current().matches(ai.active())) return;
        if (side) create();
        auto& draft = current().draft;
        if (!draft.empty() && draft.back() != '\n') draft += '\n';
        draft += "> ";
        for (char c : text) {
            draft += c;
            if (c == '\n') draft += "> ";
        }
        draft += "\n\n";
    }

    bool Chats::send(bool retry)
    {
        auto& chat = current();
        if (chat.job || !chat.matches(ai.active()) || unavailable()) return false;
        if (retry) {
            if (chat.turns.empty() || chat.turns.back().error.empty()) return false;
            auto& turn = chat.turns.back();
            turn = Turn{{std::move(turn.messages.user), {}}};
        } else {
            if (chat.draft.find_first_not_of(" \t\r\n") == std::string::npos) return false;
            if (chat.title.empty()) chat.title = firstLine(chat.draft);
            chat.turns.push_back({{std::exchange(chat.draft, {}), {}}, {}});
        }
        auto& currentTurn = chat.turns.back();
        const auto& profile = *ai.active();
        currentTurn.modelName = profile.modelName();
        currentTurn.effort = profile.reasoning;
        if (currentTurn.effort.empty() && !reasoningOptions(profile).empty()) {
            const auto& level = profile.modelInfo().defaultEffort;
            currentTurn.effort = level.empty() ? "Provider default" : "Default (" + level + ")";
        }
        currentTurn.sent = std::time(nullptr);
        currentTurn.started = std::chrono::steady_clock::now();
        Request request;
        request.instructions = instructions;
        request.input = chat.turns.back().messages.user;
        for (const auto& turn : chat.turns) {
            if (&turn == &chat.turns.back()) break;
            if (turn.error.empty()) request.history.push_back(turn.messages);
        }
        chat.job = ai.generate(std::move(request));
        return true;
    }

    void Chats::stop()
    {
        if (auto& job = current().job) job->cancel();
    }
}
