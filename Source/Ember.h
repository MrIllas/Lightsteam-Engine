#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <stdexcept>
#include <vector>
#include <Nlohmann/json.hpp>

namespace Ember
{
    enum class Provider { OpenAI, Anthropic, DeepSeek, Ollama, LMStudio, LlamaCpp, OpenCode, Unsloth };
    const char* providerName(Provider provider);
    bool local(Provider provider);
    std::string defaultEndpoint(Provider provider);

    enum InputKind : unsigned { Vision=1, Pdf=2, Audio=4, Video=8 };
    struct ImageOptions
    {
        std::string profile, model, size = "1024x1024", quality = "auto";
        int count = 1;
        bool transparent = false, comfy = false;
    };
    struct Attachment
    {
        std::string name, mime, bytes;
    };

    struct ModelInfo
    {
        std::string name, revision, defaultEffort;
        uint64_t contextWindow = 0, maxOutput = 0;
        std::vector<std::string> efforts;
        unsigned inputs = 0;
        std::string description(const std::string& id) const;
    };
    using Models = std::map<std::string, ModelInfo>;

    struct Profile
    {
        std::string id, name;
        Provider provider = Provider::OpenAI;
        std::string endpoint = defaultEndpoint(provider);
        std::string model;
        int maxTokens = 0;          // Zero uses the provider default where possible.
        float temperature = -1;     // Negative means no override.
        std::string reasoning;
        bool stream = true;
        int timeout = 120;          // Seconds
        bool hasKey = false;        // Status only. Secrets never belong in profiles.
        std::shared_ptr<const Models> models; // Last discovery for this profile, shared with the editor.
        std::map<std::string, unsigned> inputOverrides;
        unsigned inputs() const;
        const ModelInfo& modelInfo() const;
        const std::string& modelName() const;
    };

    struct Usage
    {
        uint64_t input = 0, output = 0, cached = 0, reasoning = 0;
    };

    // Missing counts are distinct from a reported zero. Cached and reasoning
    // tokens are subsets of input and output respectively.
    struct ResponseUsage
    {
        std::optional<uint64_t> input, output, cached, reasoning, reportedTotal;
        std::optional<uint64_t> total() const
        {
            if (input && output) return *input + *output;
            return reportedTotal;
        }
    };

    struct Tool
    {
        std::string name, description;
        nlohmann::json parameters;
    };

    struct Exchange
    {
        std::string user, assistant;
    };

    struct Request
    {
        std::string instructions, input;
        std::vector<Tool> tools;
        nlohmann::json schema;      // Optional JSON Schema for a structured answer.
        std::vector<Exchange> history; // Completed exchanges before input, oldest first.
        std::vector<Attachment> attachments;
        std::optional<ImageOptions> image;
        int number = 0, limit = 0, corrections = 0;
        std::string feedback;
        bool subagent = false, expectsTool = false;
        unsigned granted = 0;
    };

    // "used/limit", or only "used" when the limit is 0 (unlimited).
    std::string requestCount(int used, int limit);

    // Only structural model errors raised before execution qualify for correction.
    struct InvalidReply : std::runtime_error
    {
        explicit InvalidReply(const std::string& reason,bool tool=true) : std::runtime_error(reason),expectsTool(tool) {}
        bool expectsTool;
    };

    struct ToolCall
    {
        std::string id, name;
        nlohmann::json arguments;
    };

    struct Result
    {
        std::string error, text;
        std::vector<ToolCall> calls;
        nlohmann::json structured;
        ResponseUsage usage;
        Models models;
        int elapsedMs = 0;
        std::optional<int> firstTextMs;
        std::vector<Attachment> files;
        bool correctable = false;
        unsigned httpStatus = 0;
    };
}
