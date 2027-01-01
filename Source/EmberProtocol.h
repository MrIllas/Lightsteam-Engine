#pragma once
#include "Ember.h"
#include <functional>
#include <map>
#include <string_view>

namespace Ember
{
	bool SameConnection(const Profile& left, const Profile& right);
	std::string EffortLabel(std::string value);
	std::string EffortPreview(const Profile* profile);
	std::string AutomaticEffort(const Profile& profile, std::string_view target);
	struct RejectedEffort : std::runtime_error
	{
		using std::runtime_error::runtime_error;
	};
	bool EffortRejected(const nlohmann::json& data);
	bool SupportsTemperature(const Profile& profile);
	std::vector<std::string> ReasoningOptions(const Profile& profile);
	std::string ModelsPath(Provider provider, const std::string& cursor);
	std::string ReadModels(Provider provider, const std::string& body, Models& models);
	// Usage fields are optional. A missing, null or fractional count is left out.
	std::optional<uint64_t> Count(const nlohmann::json& data, const char* field);
	std::string ProviderError(const nlohmann::json& data, const char* fallback);
	inline constexpr const char* goUsagePath = "/inference/go/v1/usage";
	const char* PlanUsagePath(Provider provider);
	PlanUsage ReadPlanUsage(Provider provider, const std::string& body);
	struct GoEntitlementError : std::runtime_error
	{
		using std::runtime_error::runtime_error;
	};
	OpenCodeRoute CheckOpenCodePlan(
		const std::string& model, const std::function<std::string(const std::string&)>& get, std::optional<PlanUsage>& plan);
	std::string GenerationPath(
		Provider provider, OpenCodeRoute route = OpenCodeRoute::Unchecked, ImageRoute image = ImageRoute::Unknown, bool edit = false);
	std::string Encode(const Profile& profile, const Request& request);

	// One decoder per request. HTTP reads can end in the middle of any SSE line or UTF-8 character.
	class Decoder
	{
	public:
		Decoder(const Profile& profile, Result& result, std::function<void(const std::string&)> onText,
			std::function<void(RequestPhase)> onActivity = {});
		void Feed(std::string_view bytes);
		void Finish();

	private:
		void Consume(const nlohmann::json& data);
		void GetLine(std::string_view value);
		void Append(const std::string& text);
		void Signal(RequestPhase phase);
		void ReadUsage(const nlohmann::json& data);
		struct Call
		{
			std::string id, name, arguments;
		};
		std::map<int, Call> calls;
		Provider provider;
		Result& result;
		std::function<void(const std::string&)> onText;
		std::function<void(RequestPhase)> onActivity;
		bool stream, complete = false;
		const char* stopError = nullptr;
		std::string pending, event;
	};
}
