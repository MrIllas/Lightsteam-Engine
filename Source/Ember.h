#pragma once
#include <chrono>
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
	enum class Provider
	{
		OpenAI,
		Anthropic,
		DeepSeek,
		Ollama,
		LMStudio,
		LlamaCpp,
		OpenCode,
		Unsloth,
		ChatGPT,
		ClaudeCode
	};

	inline bool UsesResponses(Provider provider)
	{
		return provider == Provider::OpenAI || provider == Provider::ChatGPT;
	}

	inline bool UsesPlan(Provider provider)
	{
		return provider == Provider::ChatGPT || provider == Provider::ClaudeCode;
	}

	// Plan profiles can keep a dormant API key for an explicit switch back.
	inline Provider KeyProvider(Provider provider)
	{
		if (provider == Provider::ChatGPT) return Provider::OpenAI;
		if (provider == Provider::ClaudeCode) return Provider::Anthropic;
		return provider;
	}
	struct ProviderDetails
	{
		const char* name;
		const char* endpoint;
		const char* manageUrl;
		const char* usagePath;
		const char* planName;
		bool local;
	};
	const ProviderDetails& GetProviderDetails(Provider provider);
	const char* ProviderName(Provider provider);
	bool Local(Provider provider);
	std::string DefaultEndpoint(Provider provider);

	enum class RequestPhase
	{
		Preparing,
		CheckingPlan,
		Sending,
		Waiting,
		Thinking,
		Writing,
		PreparingAction,
		Receiving,
		Processing,
		WaitingForImage,
		ReceivingImage
	};

	enum InputKind : unsigned
	{
		Vision = 1,
		Pdf = 2,
		Audio = 4,
		Video = 8
	};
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
		bool effortUnsupported = false;
		bool thinkingToggle = false;
		size_t listOrder = 0; // Preferred order for subscription model pickers.
		std::string Description(const std::string& id) const;
	};
	using Models = std::map<std::string, ModelInfo>;

	struct Profile
	{
		std::string id, name;
		Provider provider = Provider::OpenAI;
		std::string endpoint = DefaultEndpoint(provider);
		std::string model;
		int maxTokens = 0; // Zero uses the provider default where possible.
		float temperature = -1; // Negative means no override.
		std::string reasoning; // Empty selects Automatic. "default" leaves effort to the provider.
		std::map<std::string, std::string> modelEfforts;
		std::map<std::string, std::vector<std::string>> rejectedEfforts;
		bool discoveryFailed = false;
		void RestoreEffort();
		void SetEffort(const std::string& value);
		void RefreshEfforts(std::shared_ptr<const Models> catalog);
		bool stream = true;
		int timeout = 0; // Seconds. Zero disables the request deadline.
		std::string chatGPTAccount; // Opaque local registration ID. Never a token.
		bool hasKey = false; // Status only. Secrets never belong in profiles.
		std::shared_ptr<const Models> models; // Last discovery for this profile, shared with the editor.
		std::map<std::string, unsigned> inputOverrides;
		// Tokens per model ID. A missing entry uses the reported window or the automatic threshold.
		std::map<std::string, uint64_t> windowOverrides, compactAt;
		unsigned Inputs() const;
		uint64_t ContextWindow() const; // Zero when unknown.
		const ModelInfo& GetModelInfo() const;
		const std::string& ModelName() const;
		std::vector<const Models::value_type*> ListedModels() const;
	};

	// Missing counts are distinct from a reported zero. Cached and reasoning
	// tokens are subsets of input and output respectively. So are tokens
	// written to the cache, which only affect the price of a request.
	struct ResponseUsage
	{
		std::optional<uint64_t> input, output, cached, reasoning, reportedTotal, cacheWrite;
		std::optional<uint64_t> Total() const;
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

	enum class ContextKind
	{
		Messages,
		Results,
		Tools,
		System,
		Skills,
		Project,
		References,
		Attachments,
		Count
	};
	struct ContextItem
	{
		ContextKind kind = ContextKind::Messages;
		std::string name;
		uint64_t tokens = 0;
		bool unmeasured = false; // PDFs, audio and video have no useful local estimate.
	};

	struct Request
	{
		std::string instructions, input;
		std::vector<Tool> tools;
		nlohmann::json schema; // Optional JSON Schema for a structured answer.
		std::vector<Exchange> history; // Completed exchanges before input, oldest first.
		std::vector<Attachment> attachments;
		std::optional<ImageOptions> image;
		int number = 0, limit = 0, corrections = 0;
		std::string feedback;
		std::string automaticEffort;
		std::string effortProfile, effortEndpoint, effortModel, sentEffort;
		bool omitEffort = false;
		bool subagent = false, expectsTool = false;
		bool resumingPlan = false;
		unsigned granted = 0;
		std::vector<ContextItem> context; // Local estimates. Never sent.
		std::string sessionId;
	};

	// "used/limit", or only "used" when the limit is 0 (unlimited).
	std::string RequestCount(int used, int limit);

	// Only structural model errors raised before execution qualify for correction.
	struct InvalidReply : std::runtime_error
	{
		explicit InvalidReply(const std::string& reason, bool tool = true) : std::runtime_error(reason), expectsTool(tool) {}
		bool expectsTool;
	};

	struct ToolCall
	{
		std::string id, name;
		nlohmann::json arguments;
	};

	enum class OpenCodeRoute
	{
		Unchecked,
		Go,
		GoLimited,
		NoSubscription,
		ModelNotIncluded
	};

	struct PlanMeter
	{
		std::string label, value;
		std::optional<unsigned> percent;
		std::optional<std::chrono::sys_seconds> resetsAt;
		bool limited = false;
	};

	struct PlanUsage
	{
		Provider provider;
		std::string name;
		std::vector<PlanMeter> meters;
		std::optional<std::chrono::sys_seconds> resetsAt;
		std::optional<std::chrono::sys_seconds> renewsAt;
	};

	struct Result
	{
		std::string error, text;
		std::vector<ToolCall> calls;
		nlohmann::json structured;
		ResponseUsage usage;
		std::optional<double> cost; // Estimated USD. Missing when the request could not be priced.
		Models models;
		int elapsedMs = 0;
		std::optional<int> firstTextMs;
		std::vector<Attachment> files;
		bool correctable = false;
		bool effortRejected = false;
		unsigned httpStatus = 0;
		OpenCodeRoute openCodeRoute = OpenCodeRoute::Unchecked;
		std::optional<PlanUsage> planUsage;
	};
}
