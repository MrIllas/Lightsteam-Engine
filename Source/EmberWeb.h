#pragma once
#include "Ember.h"

namespace Ember
{
	struct WebRecord;
	// Kept as the findings of a request that never finished. The same question can be asked again.
	inline constexpr const char* interruptedResearch = "Research interrupted.";
	std::vector<WebRecord> ReadWebHistory(const nlohmann::json& row);
	std::string WebConnection(const Profile& profile);
	bool SupportsWeb(const Profile& profile);
	bool PublicWebQuery(std::string_view query);
	bool PublicWebUrl(std::string_view url);
	void ReadWebSources(const nlohmann::json& data, Result& result);
	Request WebRequest(const std::string& query);
	std::string EncodeWeb(const Profile& profile, const std::string& query);
}
