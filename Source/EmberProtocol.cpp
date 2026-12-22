#include "EmberProtocol.h"
#include <algorithm>
#include <stdexcept>

namespace Ember
{
    using Json = nlohmann::json;

    const ModelInfo& Profile::modelInfo() const
    {
        static const ModelInfo unknown;
        if (!models) return unknown;
        auto it = models->find(model);
        return it == models->end() ? unknown : it->second;
    }

    const std::string& Profile::modelName() const
    {
        const auto& name = modelInfo().name;
        return name.empty() ? model : name;
    }

    std::string ModelInfo::description(const std::string& id) const
    {
        std::string text = name.empty() || name == id ? id : name + "\n" + id;
        if (!revision.empty()) text += "\nRevision  " + revision;
        if (contextWindow) text += "\nContext window  " + std::to_string(contextWindow);
        if (maxOutput) text += "\nMaximum output  " + std::to_string(maxOutput);
        if (!efforts.empty()) {
            text += "\nReasoning effort ";
            for (const auto& level : efforts) text += " " + level;
        }
        if (!defaultEffort.empty()) text += "\nDefault effort  " + defaultEffort;
        return text;
    }

    // Unknown model IDs are still usable with provider defaults.
    std::vector<std::string> reasoningOptions(const Profile& profile)
    {
        const auto& id = profile.model;
        const auto& levels = profile.modelInfo().efforts;
        if (!levels.empty() && !local(profile.provider)) {
            auto options = levels;
            if (profile.provider == Provider::DeepSeek && !std::ranges::contains(options, "none"))
                options.insert(options.begin(), "none");
            return options;
        }
        if (profile.provider == Provider::DeepSeek)
            return { "none", "low", "high", "max" };
        if (profile.provider == Provider::Anthropic)
        {
            if (id.starts_with("claude-opus-4-5") || id.starts_with("claude-sonnet-4-6"))
                return { "low", "medium", "high" };
            if (id.starts_with("claude-opus-4-6"))
                return { "low", "medium", "high", "max" };
            if (id.starts_with("claude-opus-4-7") || id.starts_with("claude-opus-4-8") ||
                id.starts_with("claude-opus-5") || id.starts_with("claude-sonnet-5") ||
                id.starts_with("claude-haiku-5") || id.starts_with("claude-fable-5") || id.starts_with("claude-mythos-5"))
                return { "low", "medium", "high", "xhigh", "max" };
        }
        if (profile.provider == Provider::OpenAI)
        {
            if (id.starts_with("gpt-6.3-astra")) return { "low", "medium", "high", "xhigh", "max" };
            if (id.starts_with("gpt-6")) return { "low", "medium", "high", "xhigh" };
            if (id.starts_with("gpt-5.1")) return { "none", "low", "medium", "high" };
            if (id.starts_with("gpt-5.")) return { "none", "low", "medium", "high", "xhigh" };
            if (id.starts_with("gpt-5")) return { "minimal", "low", "medium", "high" };
            if (id.starts_with("o1") || id.starts_with("o3") || id.starts_with("o4"))
                return { "low", "medium", "high" };
        }
        return {};
    }

    bool supportsTemperature(const Profile& profile)
    {
        const auto& id = profile.model;
        switch (profile.provider)
        {
        case Provider::OpenAI:
            return id.starts_with("gpt-4") || id.starts_with("gpt-3.5") ||
                (profile.reasoning == "none" && (id.starts_with("gpt-5.1") || id.starts_with("gpt-5.2")
                    || id.starts_with("gpt-5.3") || id.starts_with("gpt-5.4")));
        case Provider::Anthropic:
            return id.starts_with("claude-3") || id.starts_with("claude-sonnet-4") ||
                id.starts_with("claude-haiku-4") || (id.starts_with("claude-opus-4") &&
                    !id.starts_with("claude-opus-4-7") && !id.starts_with("claude-opus-4-8"));
        case Provider::DeepSeek:
            return profile.reasoning == "none";
        default:
            return true;
        }
    }

    std::string modelsPath(Provider provider, const std::string& cursor)
    {
        if (provider == Provider::DeepSeek) return "/models";
        if (cursor.empty()) return "/v1/models";
        std::string path = provider == Provider::Anthropic ? "/v1/models?after_id=" : "/v1/models?after=";
        for (unsigned char c : cursor)
        {
            if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                || c == '-' || c == '_' || c == '.') path += c;
            else
            {
                static constexpr char hex[] = "0123456789ABCDEF";
                path += '%';
                path += hex[c >> 4];
                path += hex[c & 15];
            }
        }
        return path;
    }

    static std::string label(const Json& entry, const char* field)
    {
        auto it = entry.find(field);
        if (it == entry.end()) return {};
        if (it->is_number_unsigned()) return it->dump();
        if (!it->is_string()) return {};
        const auto& value = it->get_ref<const std::string&>();
        return value.find_first_of("\r\n\0", 0, 3) == value.npos ? value : std::string{};
    }

    static std::optional<uint64_t> count(const Json& data, const char* field)
    {
        auto it = data.find(field);
        if (it == data.end() || !it->is_number_unsigned()) return std::nullopt;
        return it->get<uint64_t>();
    }

    // Error messages and even arbitrary field values can echo prompts or credentials.
    // Only emit identifiers we recognize, with our own explanation.
    std::string providerError(const Json& data, const char* fallback)
    {
        const auto& response = data.contains("response") ? data.at("response") : data;
        const auto& error = response.contains("error") ? response.at("error") : response;
        static constexpr struct { const char* code; const char* reason; } reasons[] = {
            {"unsupported_parameter", "This model does not support this parameter."},
            {"unsupported_value", "This model does not support the supplied parameter value."},
            {"invalid_value", "The provider rejected the supplied parameter value."},
            {"missing_required_parameter", "A required parameter is missing."},
            {"invalid_request_error", "The provider rejected the request. Check the model and parameters."},
            {"model_not_found", "The model is unavailable or this account lacks access."},
            {"not_found_error", "The requested resource was not found."},
            {"context_length_exceeded", "The request exceeds the model's context limit."},
            {"invalid_api_key", "The provider rejected the API key."},
            {"authentication_error", "The provider could not authenticate this request."},
            {"permission_error", "This account lacks permission for the operation."},
            {"insufficient_quota", "The account has insufficient quota."},
            {"rate_limit_exceeded", "The provider's rate limit was exceeded."},
            {"rate_limit_error", "The provider's rate limit was exceeded."},
            {"overloaded_error", "The provider is overloaded. Try again later."},
            {"server_error", "The provider reported an internal server error."},
            {"api_error", "The provider reported an internal API error."}
        };
        std::string reason = fallback;
        for (auto field : {"code", "type"}) {
            const auto value = error.find(field);
            if (value == error.end() || !value->is_string()) continue;
            const auto match = std::ranges::find_if(reasons, [&](const auto& item) { return *value == item.code; });
            if (match == std::end(reasons)) continue;
            reason = match->reason;
            reason += field == std::string_view("code") ? "\nError code: " : "\nError type: ";
            reason += match->code;
            break;
        }
        if (auto param = error.find("param"); param != error.end()) {
            for (auto name : {"model", "temperature", "max_tokens", "max_output_tokens", "max_completion_tokens",
                    "reasoning", "reasoning.effort", "reasoning_effort", "output_config.effort", "stream",
                    "stream_options", "input", "instructions", "messages", "tools", "response_format",
                    "text.format", "output_config.format", "store"}) {
                if (*param == name) {
                    reason += "\nParameter: ";
                    reason += name;
                    break;
                }
            }
        }
        return reason;
    }

    std::string readModels(Provider provider, const std::string& body, Models& models)
    try
    {
        const auto page = Json::parse(body);
        if (page.contains("error") && !page.at("error").is_null())
            throw std::runtime_error(providerError(page, "The provider could not list models."));
        const auto& data = page.at("data");
        if (!data.is_array()) throw std::runtime_error("Expected a list of models.");
        for (const auto& entry : data)
        {
            auto id = entry.at("id").get<std::string>();
            if (id.empty() || id.find_first_of("\r\n\0", 0, 3) != std::string::npos) continue;
            auto& info = models.insert_or_assign(id, ModelInfo{}).first->second;
            info.name = label(entry, "display_name");
            if (info.name.empty()) info.name = label(entry, "name");
            info.revision = label(entry, "revision");
            if (info.revision.empty()) info.revision = label(entry, "version");
            info.contextWindow = count(entry, "context_window").value_or(0);
            info.maxOutput = count(entry, "max_output_tokens").value_or(0);
            auto effort = entry.find("effort");
            if (effort == entry.end() || !effort->is_object()) continue;
            info.defaultEffort = label(*effort, "default_level");
            auto levels = effort->find("supported_levels");
            if (levels == effort->end() || !levels->is_array()) continue;
            for (const auto& level : *levels) {
                if (!level.is_string()) continue;
                const auto& value = level.get_ref<const std::string&>();
                if (!value.empty() && value.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == value.npos
                    && !std::ranges::contains(info.efforts, value)) info.efforts.push_back(value);
            }
        }
        if ((provider == Provider::OpenAI || provider == Provider::Anthropic) && page.value("has_more", false))
        {
            auto next = page.at("last_id").get<std::string>();
            if (next.empty() || data.empty()) throw std::runtime_error("Invalid model list cursor.");
            return next;
        }
        return {};
    }
    catch (const Json::exception&)
    {
        throw std::runtime_error("Invalid model list. Check the provider and server URL.");
    }

    std::string generationPath(Provider provider)
    {
        if (provider == Provider::OpenAI) return "/v1/responses";
        if (provider == Provider::Anthropic) return "/v1/messages";
        if (provider == Provider::DeepSeek) return "/chat/completions";
        return "/v1/chat/completions";
    }

    std::string encode(const Profile& profile, const Request& request)
    try
    {
        const bool openAI = profile.provider == Provider::OpenAI;
        const bool claude = profile.provider == Provider::Anthropic;
        Json body = { {"model", profile.model}, {"stream", profile.stream} };
        if (profile.maxTokens > 0) body[openAI ? "max_output_tokens" : "max_tokens"] = profile.maxTokens;
        else if (claude) body["max_tokens"] = 4096; // Required by the Messages API.
        if (profile.temperature >= 0 && supportsTemperature(profile)) body["temperature"] = profile.temperature;
        if (!profile.reasoning.empty())
        {
            const auto options = reasoningOptions(profile);
            if (std::find(options.begin(), options.end(), profile.reasoning) == options.end())
                throw std::runtime_error("Select a supported reasoning effort or use the model default.");
            if (openAI) body["reasoning"]["effort"] = profile.reasoning;
            else if (claude) body["output_config"]["effort"] = profile.reasoning;
            else body["reasoning_effort"] = profile.reasoning;
        }

        auto instructions = request.instructions;
        if (!request.schema.is_null())
        {
            if (!request.schema.is_object()) throw std::runtime_error("Expected a JSON Schema object.");
            Json format = { {"schema", request.schema}, {"name", "result"}, {"strict", true} };
            if (openAI)
            {
                format["type"] = "json_schema";
                body["text"]["format"] = format;
            }
            else if (claude)
                body["output_config"]["format"] = { {"type", "json_schema"}, {"schema", request.schema} };
            else if (profile.provider == Provider::DeepSeek)
            {
                // Chat Completions offers JSON mode, not server-enforced JSON Schema.
                body["response_format"] = { {"type", "json_object"} };
                instructions += "\nReturn only a JSON object following this schema:\n" + request.schema.dump();
            }
            else body["response_format"] = { {"type", "json_schema"}, {"json_schema", format} };
        }
        for (const auto& tool : request.tools)
        {
            if (tool.name.empty() || !tool.parameters.is_object())
                throw std::runtime_error("A tool needs a name and a JSON Schema object.");
            Json def = { {"name", tool.name}, {"description", tool.description},
                {claude ? "input_schema" : "parameters", tool.parameters} };
            if (openAI)
            {
                def["type"] = "function";
                def["strict"] = false;
            }
            else if (!claude) def = Json{ {"type", "function"}, {"function", def} };
            body["tools"].push_back(std::move(def));
        }

        if (openAI) body["store"] = false;
        if (!instructions.empty())
        {
            if (openAI) body["instructions"] = instructions;
            else if (claude) body["system"] = instructions;
            else body["messages"].push_back({ {"role", "system"}, {"content", instructions} });
        }
        if (openAI && request.history.empty()) body["input"] = request.input;
        else
        {
            auto& messages = body[openAI ? "input" : "messages"];
            for (const auto& exchange : request.history)
            {
                messages.push_back({ {"role", "user"}, {"content", exchange.user} });
                messages.push_back({ {"role", "assistant"}, {"content", exchange.assistant} });
            }
            messages.push_back({ {"role", "user"}, {"content", request.input} });
        }
        if (profile.stream && !openAI && !claude) body["stream_options"]["include_usage"] = true;
        return body.dump();
    }
    catch (const Json::exception&)
    {
        throw std::runtime_error("Unable to serialize this AI request. Check the schema and UTF-8 input.");
    }

    Decoder::Decoder(const Profile& profile, Result& result, std::function<void(const std::string&)> onText)
        : provider(profile.provider), result(result), onText(std::move(onText)), stream(profile.stream)
    {
    }

    void Decoder::append(const std::string& text)
    {
        if (text.empty()) return;
        result.text += text;
        if (onText) onText(text);
    }

    // Providers report cumulative usage, including a final empty choices chunk in Chat Completions.
    void Decoder::usage(const Json& data)
    {
        auto it = data.find("usage");
        if (it == data.end() || !it->is_object()) return;
        const auto& u = *it;
        auto& totals = result.usage;
        if (auto n = count(u, "total_tokens")) totals.reportedTotal = n;
        if (provider == Provider::Anthropic)
        {
            if (auto input = count(u, "input_tokens"))
            {
                if (auto cached = count(u, "cache_read_input_tokens")) totals.cached = cached;
                totals.input = *input + totals.cached.value_or(0) + count(u, "cache_creation_input_tokens").value_or(0);
            }
            if (auto n = count(u, "output_tokens")) totals.output = n;
            return;
        }

        const bool responses = provider == Provider::OpenAI;
        if (auto n = count(u, responses ? "input_tokens" : "prompt_tokens")) totals.input = n;
        if (auto n = count(u, responses ? "output_tokens" : "completion_tokens")) totals.output = n;
        if (auto n = count(u, "prompt_cache_hit_tokens")) totals.cached = n;
        const auto input = u.find(responses ? "input_tokens_details" : "prompt_tokens_details");
        const auto output = u.find(responses ? "output_tokens_details" : "completion_tokens_details");
        if (input != u.end())
            if (auto n = count(*input, "cached_tokens")) totals.cached = n;
        if (output != u.end())
            if (auto n = count(*output, "reasoning_tokens")) totals.reasoning = n;
    }

    void Decoder::consume(const Json& data)
    {
        const auto type = data.value("type", "");
        if (provider == Provider::OpenAI && data.contains("response")) usage(data.at("response"));
        if (type == "error" || type == "response.failed" || (data.contains("error") && !data.at("error").is_null())) {
            auto reason = providerError(data, "The provider reported a generation error without a recognized code.");
            if (type == "error" || type == "response.failed") reason += "\nEvent: " + type;
            throw std::runtime_error(reason);
        }
        if (provider == Provider::OpenAI)
        {
            if (type == "response.output_text.delta") append(data.at("delta"));
            if (type == "response.incomplete") throw std::runtime_error("Incomplete response. Check the output limit.");
            if (stream && type != "response.completed") return;

            // Completed Responses include all output items, including final, unfragmented tool arguments.
            const auto& response = stream ? data.at("response") : data;
            if (!stream) usage(response);
            if (response.value("status", "completed") != "completed")
                throw std::runtime_error("Response did not complete. Check the model and output limit.");
            const bool readText = result.text.empty();
            for (const auto& item : response.at("output"))
            {
                if (item.at("type") == "function_call")
                    result.calls.push_back({ item.at("call_id"), item.at("name"),
                        Json::parse(item.at("arguments").get_ref<const std::string&>()) });
                if (item.at("type") == "message")
                {
                    for (const auto& part : item.at("content"))
                    {
                        if (part.at("type") == "refusal") throw std::runtime_error("The model declined this request.");
                        if (readText && part.at("type") == "output_text") append(part.at("text"));
                    }
                }
            }
            complete = true;
        }
        else if (provider == Provider::Anthropic)
        {
            usage(type == "message_start" ? data.at("message") : data);
            const auto& status = type == "message_delta" ? data.at("delta") : data;
            if (status.contains("stop_reason"))
            {
                const auto& reason = status.at("stop_reason");
                if (reason == "max_tokens" || reason == "model_context_window_exceeded")
                    throw std::runtime_error("Incomplete response. Check the context and output limits.");
                if (reason == "refusal") throw std::runtime_error("The model declined this request.");
            }
            if (!stream)
            {
                for (const auto& block : data.at("content"))
                {
                    if (block.at("type") == "text") append(block.at("text"));
                    if (block.at("type") == "tool_use")
                        result.calls.push_back({ block.at("id"), block.at("name"), block.at("input") });
                }
                complete = true;
            }
            else if (type == "content_block_start")
            {
                const auto& block = data.at("content_block");
                if (block.at("type") == "text") append(block.at("text"));
                if (block.at("type") == "tool_use")
                    calls[data.at("index").get<int>()] = { block.at("id"), block.at("name"), {} };
            }
            else if (type == "content_block_delta")
            {
                const auto& delta = data.at("delta");
                if (delta.at("type") == "text_delta") append(delta.at("text"));
                if (delta.at("type") == "input_json_delta")
                    calls[data.at("index").get<int>()].arguments += delta.at("partial_json").get_ref<const std::string&>();
            }
            else if (type == "message_stop") complete = true;
        }
        else
        {
            usage(data);
            for (const auto& choice : data.at("choices"))
            {
                if (choice.value("index", 0) != 0) continue;
                if (choice.contains("finish_reason") && !choice.at("finish_reason").is_null())
                {
                    const auto& reason = choice.at("finish_reason");
                    // The last usage-only chunk can follow a truncated answer.
                    if (reason == "length") stopError = "Incomplete response. Increase the output limit.";
                    else if (reason != "stop" && reason != "tool_calls")
                        stopError = "The model stopped before completing the request.";
                    if (stopError) continue;
                }
                const auto& msg = choice.at(stream ? "delta" : "message");
                if (msg.contains("content") && !msg.at("content").is_null()) append(msg.at("content"));
                if (!msg.contains("tool_calls")) continue;
                int index = 0;
                for (const auto& item : msg.at("tool_calls"))
                {
                    auto& call = calls[item.value("index", index++)];
                    call.id += item.value("id", "");
                    const auto& function = item.at("function");
                    call.name += function.value("name", "");
                    call.arguments += function.value("arguments", "");
                }
            }
            if (!stream) complete = true;
        }
    }

    void Decoder::line(std::string_view value)
    {
        if (value.ends_with('\r')) value.remove_suffix(1);
        if (value.starts_with("data:"))
        {
            value.remove_prefix(5);
            if (value.starts_with(' ')) value.remove_prefix(1);
            if (!event.empty()) event += '\n';
            event.append(value);
        }
        else if (value.empty() && !event.empty())
        {
            if (event == "[DONE]" && provider != Provider::OpenAI && provider != Provider::Anthropic)
                complete = true;
            else consume(Json::parse(event));
            event.clear();
        }
    }

    void Decoder::feed(std::string_view bytes)
    try
    {
        const auto start = pending.size();
        pending.append(bytes);
        if (!stream) return;
        size_t pos = 0;
        for (auto end = pending.find('\n', start); end != std::string::npos; end = pending.find('\n', pos))
        {
            line(std::string_view(pending).substr(pos, end - pos));
            pos = end + 1;
        }
        pending.erase(0, pos);
    }
    catch (const Json::exception&)
    {
        throw std::runtime_error("Invalid provider stream. Check the server and model.");
    }

    void Decoder::finish()
    try
    {
        if (stream) feed("\n\n");
        else consume(Json::parse(pending));
        if (stopError) throw std::runtime_error(stopError);
        if (!complete) throw std::runtime_error("The provider closed the response before completion.");
        for (auto& [index, call] : calls)
        {
            if (provider == Provider::Anthropic && call.arguments.empty()) call.arguments = "{}";
            result.calls.push_back({ std::move(call.id), std::move(call.name), Json::parse(call.arguments) });
        }
        for (const auto& call : result.calls)
            if (call.name.empty() || !call.arguments.is_object())
                throw std::runtime_error("The model returned an invalid tool call.");
        if (result.text.empty() && result.calls.empty())
            throw std::runtime_error("The model returned no text or tool calls. Check the output limit.");
    }
    catch (const Json::exception&)
    {
        throw std::runtime_error("Invalid provider response or tool arguments. Check the server and model.");
    }
}
