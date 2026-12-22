#pragma once
#include "EmberChat.h"

class EmberComposer
{
public:
    enum class Action { None, Send, Stop };
    float Height(const std::string& draft, float width, float maxHeight) const;
    Action Draw(ModuleAI& ai, Ember::Conversation& chat, float height, bool canSend, bool focus);
    std::string error;

private:
    bool Picker(ModuleAI& ai, float width);
    bool ModelList(const ModuleAI& ai, Ember::Profile& choice);
    struct Discovery
    {
        Ember::Profile source;
        Ember::Job job;
        std::string error;
    };
    std::map<std::string, Discovery> discoveries;
    std::string filter;
};
