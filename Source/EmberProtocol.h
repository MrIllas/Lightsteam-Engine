#pragma once
#include "Ember.h"
#include <functional>
#include <map>
#include <string_view>

namespace Ember
{
    bool supportsTemperature(const Profile& profile);
    std::vector<std::string> reasoningOptions(const Profile& profile);
    std::string modelsPath(Provider provider, const std::string& cursor);
    std::string readModels(Provider provider, const std::string& body, Models& models);
    std::string providerError(const nlohmann::json& data, const char* fallback);
    std::string generationPath(Provider provider);
    std::string encode(const Profile& profile, const Request& request);

    // One decoder per request. HTTP reads can end in the middle of any SSE line or UTF-8 character.
    class Decoder
    {
    public:
        Decoder(const Profile& profile, Result& result, std::function<void(const std::string&)> onText);
        void feed(std::string_view bytes);
        void finish();

    private:
        void consume(const nlohmann::json& data);
        void line(std::string_view value);
        void append(const std::string& text);
        void usage(const nlohmann::json& data);
        struct Call { std::string id, name, arguments; };
        std::map<int, Call> calls;
        Provider provider;
        Result& result;
        std::function<void(const std::string&)> onText;
        bool stream, complete = false;
        const char* stopError = nullptr;
        std::string pending, event;
    };
}
