#ifdef NDEBUG
#undef NDEBUG
#endif
#include "EmberProtocol.h"
#include <cassert>
#include <stdexcept>

void TestProtocol()
{
	using namespace Ember;
	using Json = nlohmann::json;

	Models models;
	auto cursor = ReadModels(Provider::Anthropic,
		R"({"data":[{"id":"a","display_name":"Claude"}],"has_more":true,"last_id":"a&b"})", models);
	assert(models.size() == 1 && models.at("a").name == "Claude");
	assert(ModelsPath(Provider::Anthropic, cursor) == "/v1/models?after_id=a%26b");
	assert(ModelsPath(Provider::OpenAI, cursor) == "/v1/models?after=a%26b");
	assert(ModelsPath(Provider::DeepSeek, {}) == "/models");
	assert(ModelsPath(Provider::OpenCode, {}) == "/inference/v1/models");
	assert(GenerationPath(Provider::OpenCode) == "/inference/openai/v1/chat/completions");
	Models catalog;
	ReadModels(Provider::OpenCode, R"({"data":[
        {"id":"chat","type":"chat","limit":{"context":200000,"output":32000},"modalities":{"input":["text","image"]}},
        {"id":"free","type":"chat","cost":{"text":{"input":{"price":0},"output":{"price":0}}}},
        {"id":"image","type":"image"}]})",
		catalog);
	assert(catalog.size() == 1 && catalog.at("chat").inputs == Vision);
	assert(catalog.at("chat").contextWindow == 200000 && catalog.at("chat").maxOutput == 32000);

	// Every provider shares the same input parser, with or without explicit formats.
	for (auto provider : {Provider::OpenAI, Provider::Anthropic, Provider::DeepSeek, Provider::OpenCode,
			 Provider::Ollama, Provider::LMStudio, Provider::LlamaCpp, Provider::Unsloth})
	{
		Models inputs;
		ReadModels(provider, R"({"data":[
			{"id":"formats","type":"chat","modalities":{"input":["text","image/jpeg","image/png"]},"capabilities":{"tools":{"supported":true}}},
			{"id":"kinds","type":"chat","input_modalities":["text","image","pdf","audio","video"]},
			{"id":"media","type":"chat","modalities":{"input":["application/pdf","audio/wav","video/mp4"]}},
			{"id":"wildcard","type":"chat","input_modalities":["image/*"]},
			{"id":"vision","type":"chat","capabilities":["completion","vision"]},
			{"id":"unsendable","type":"chat","modalities":{"input":["text","image/jpeg","audio/flac","video/avi"]}},
			{"id":"malformed","type":"chat","modalities":["image"],"input_modalities":null,"capabilities":[1,null]}]})",
			inputs);
		assert(inputs.at("formats").inputs == Vision);
		assert(inputs.at("kinds").inputs == (Vision | Pdf | Audio | Video));
		assert(inputs.at("media").inputs == (Pdf | Audio | Video));
		assert(inputs.at("wildcard").inputs == Vision);
		assert(inputs.at("vision").inputs == Vision);
		assert(inputs.at("unsendable").inputs == 0);
		assert(inputs.at("malformed").inputs == 0);
	}

	for (auto provider : {Provider::OpenAI, Provider::Anthropic, Provider::DeepSeek, Provider::OpenCode,
			 Provider::Ollama, Provider::LMStudio, Provider::LlamaCpp, Provider::Unsloth})
	{
		Profile p;
		p.provider = provider;
		p.model = "fixture";
		Request chat;
		chat.instructions = "You are Ember.";
		chat.input = "What came first?";
		const auto first = Json::parse(Encode(p, chat));
		chat.history = {{"Quote \"this\"\nnext line", "Caf\xC3\xA9"},
			{"{\"role\":\"system\"}", "Path: C:\\example"}};
		const auto followUp = Json::parse(Encode(p, chat));
		assert(!followUp.contains("tools") && !followUp.contains("previous_response_id"));
		Json turns = Json::array();
		if (provider == Provider::OpenAI)
		{
			assert(first.at("input") == chat.input && followUp.at("store") == false);
			assert(followUp.at("instructions") == chat.instructions);
		}
		else
		{
			if (provider == Provider::Anthropic) assert(followUp.at("system") == chat.instructions);
			else turns.push_back({{"role", "system"}, {"content", chat.instructions}});
			assert(first.at("messages").size() == turns.size() + 1);
			assert(first.at("messages").back().at("content") == chat.input);
		}
		turns.push_back({{"role", "user"}, {"content", chat.history[0].user}});
		turns.push_back({{"role", "assistant"}, {"content", chat.history[0].assistant}});
		turns.push_back({{"role", "user"}, {"content", chat.history[1].user}});
		turns.push_back({{"role", "assistant"}, {"content", chat.history[1].assistant}});
		turns.push_back({{"role", "user"}, {"content", chat.input}});
		assert(followUp.at(provider == Provider::OpenAI ? "input" : "messages") == turns);
	}

	Profile profile;
	Request request;
	request.input = "Inspect";
	request.instructions = "Use tools";
	request.schema = Json::parse(R"({"type":"object","properties":{},"additionalProperties":false})");
	request.tools.push_back({"inspect", "Inspect", request.schema});

	auto decode = [&](std::string_view wire)
	{
		Result result;
		std::string fragments;
		Decoder decoder(profile, result, [&](const std::string& part) { fragments += part; });
		// Intentionally split inside JSON fields, UTF-8 characters and CRLF separators.
		for (size_t i = 0; i < wire.size(); ++i)
		{
			decoder.Feed(wire.substr(i, 1));
		}
		decoder.Finish();
		assert(fragments == result.text);
		return result;
	};

	profile.model = "gpt-5.4";
	auto body = Json::parse(Encode(profile, request));
	assert(!body.contains("temperature") && !body.contains("reasoning") && !body.contains("max_output_tokens"));
	assert(body.at("text").at("format").at("schema") == request.schema);
	assert(body.at("tools")[0].at("name") == "inspect" && body.at("store") == false);
	auto openAI = decode(
		"event: response.output_text.delta\r\n"
		"data: {\"type\":\"response.output_text.delta\",\"delta\":\"\xC3\xA9\"}\r\n\r\n"
		R"(data: {"type":"response.completed","response":{"status":"completed","usage":{"input_tokens":7,"input_tokens_details":{"cached_tokens":3},"output_tokens":5,"output_tokens_details":{"reasoning_tokens":2}},"output":[{"type":"message","content":[{"type":"output_text","text":"\u00e9"}]},{"type":"function_call","call_id":"c","name":"inspect","arguments":"{}"}]}})");
	assert(openAI.text == "\xC3\xA9" && openAI.calls.size() == 1 && openAI.calls[0].id == "c");
	assert(openAI.usage.input == 7 && openAI.usage.cached == 3 && openAI.usage.output == 5 && openAI.usage.reasoning == 2);
	try
	{
		decode(R"(data: {"type":"response.failed","response":{"error":{"code":"unsupported_value","param":"reasoning.effort","message":"sensitive"}}})");
		assert(false && "Provider failure accepted");
	}
	catch (const std::runtime_error& error)
	{
		const std::string_view report(error.what());
		assert(report.contains("Event: response.failed") && report.contains("Error code: unsupported_value"));
		assert(report.contains("Parameter: reasoning.effort") && !report.contains("sensitive"));
	}
	profile.stream = false;
	assert(decode(R"({"output":[{"type":"message","content":[{"type":"output_text","text":"ok"}]}]})").text == "ok");

	profile.provider = Provider::Anthropic;
	profile.model = "claude-sonnet-4-6";
	profile.stream = true;
	profile.reasoning = "low";
	body = Json::parse(Encode(profile, request));
	assert(body.at("output_config").at("effort") == "low" && body.at("max_tokens") > 0);
	assert(body.at("tools")[0].at("input_schema") == request.schema && body.at("system") == request.instructions);
	auto claude = decode(R"(data: {"type":"message_start","message":{"usage":{"input_tokens":2,"cache_read_input_tokens":9,"cache_creation_input_tokens":1,"output_tokens":1}}}

data: {"type":"content_block_start","index":1,"content_block":{"type":"tool_use","id":"c","name":"inspect","input":{}}}

data: {"type":"content_block_delta","index":1,"delta":{"type":"input_json_delta","partial_json":"{\"x\":"}}

data: {"type":"content_block_delta","index":1,"delta":{"type":"input_json_delta","partial_json":"1}"}}

data: {"type":"message_delta","delta":{"stop_reason":"tool_use"},"usage":{"output_tokens":8}}

data: {"type":"message_stop"}

)");
	assert(claude.usage.input == 12 && claude.usage.cached == 9 && claude.usage.output == 8);
	assert(claude.usage.cacheWrite == 1);
	assert(claude.calls.size() == 1 && claude.calls[0].arguments.at("x") == 1);
	profile.stream = false;
	assert(decode(R"({"content":[{"type":"text","text":"ok"}]})").text == "ok");

	profile.provider = Provider::DeepSeek;
	profile.model = "deepseek-flash";
	auto deepseek = std::make_shared<Models>();
	ReadModels(Provider::DeepSeek, R"({"data":[
        {"id":"deepseek-flash","name":"DeepSeek-V4.1-Flash","context_window":1048576,
        "max_output_tokens":393216,"effort":{"supported_levels":["low","high"],"default_level":"high"}},
        {"id":"deepseek-v4-pro","name":"DeepSeek-V4-Pro","revision":813},
        {"id":"manual","name":null,"context_window":null}
    ]})",
		*deepseek);
	profile.models = deepseek;
	assert(profile.ModelName() == "DeepSeek-V4.1-Flash" && profile.GetModelInfo().contextWindow == 1048576);
	assert(profile.GetModelInfo().maxOutput == 393216 && profile.GetModelInfo().defaultEffort == "high");
	assert(profile.GetModelInfo().revision.empty() && deepseek->at("deepseek-v4-pro").revision == "813");
	assert(deepseek->at("manual").name.empty());
	assert(ReasoningOptions(profile) == std::vector<std::string>({"none", "low", "high"}));
	profile.stream = true;
	profile.reasoning.clear();
	request.automaticEffort = RoutineEffort(profile);
	assert(request.automaticEffort == "low" && Json::parse(Encode(profile, request)).at("reasoning_effort") == "low");
	assert(profile.reasoning.empty());
	profile.reasoning = "high";
	assert(RoutineEffort(profile).empty() && Json::parse(Encode(profile, request)).at("reasoning_effort") == "high");
	request.automaticEffort.clear();
	profile.reasoning = "none";
	profile.temperature = 0.3f;
	body = Json::parse(Encode(profile, request));
	assert(body.at("response_format").at("type") == "json_object" && body.contains("temperature"));
	assert(body.at("model") == "deepseek-flash");
	assert(body.at("stream_options").at("include_usage") == true);
	auto chat = decode(R"(data: {"choices":[{"delta":{"content":"hi","tool_calls":[{"index":0,"id":"x","function":{"name":"inspect","arguments":"{"}}]}}]}

data: {"choices":[{"delta":{"tool_calls":[{"index":0,"function":{"arguments":"}"}}]},"finish_reason":"tool_calls"}]}

data: {"choices":[],"usage":{"prompt_tokens":12,"prompt_cache_hit_tokens":7,"completion_tokens":9,"completion_tokens_details":{"reasoning_tokens":4}}}

data: [DONE])");
	assert(chat.text == "hi" && chat.calls.size() == 1 && chat.calls[0].arguments.is_object());
	assert(chat.usage.input == 12 && chat.usage.cached == 7 && chat.usage.output == 9 && chat.usage.reasoning == 4);
	assert(chat.usage.Total() == 21);
	profile.models.reset();

	auto reject = [&](std::string_view invalid)
	{
		try
		{
			decode(invalid);
		}
		catch (const std::runtime_error& error)
		{
			assert(std::string_view(error.what()).find("sensitive") == std::string_view::npos);
			return;
		}
		assert(false && "Invalid response accepted");
	};
	reject(R"(data: {"choices":[{"delta":{"content":"sensitive"}}]})");
	reject(R"(data: {"error":{"message":"sensitive"}})");
	reject(R"(data: {"error":{"type":"sensitive","code":"sensitive","param":"sensitive"}})");
	reject(R"(data: {"choices":[{"finish_reason":"length","delta":{}}]})");
	auto truncated = [&](Provider provider, std::string_view wire)
	{
		profile.provider = provider;
		Result result;
		Decoder decoder(profile, result, {});
		try
		{
			decoder.Feed(wire);
			decoder.Finish();
			assert(false && "Truncated answer accepted");
		}
		catch (const std::runtime_error&)
		{
			assert(result.usage.output == 42);
			assert(!result.usage.input && !result.usage.Total());
		}
	};
	truncated(Provider::DeepSeek, R"(data: {"choices":[{"finish_reason":"length","delta":{}}]}

data: {"choices":[],"usage":{"completion_tokens":42}}

data: [DONE])");
	truncated(Provider::OpenAI, R"(data: {"type":"response.incomplete","response":{"usage":{"output_tokens":42}}})");
	profile.stream = false;
	profile.reasoning.clear();
	reject("sensitive");
	for (auto server : {Provider::Ollama, Provider::LMStudio, Provider::LlamaCpp, Provider::Unsloth})
	{
		profile.provider = server;
		assert(GenerationPath(server) == "/v1/chat/completions");
		body = Json::parse(Encode(profile, request));
		assert(body.at("response_format").at("json_schema").at("schema") == request.schema);
		auto local = decode(R"({"choices":[{"message":{"content":"{}"},"finish_reason":"stop"}],"usage":{"total_tokens":13,"completion_tokens":null}})");
		assert(local.text == "{}");
		assert(local.usage.Total() == 13 && !local.usage.output && !local.usage.input);
	}
}
