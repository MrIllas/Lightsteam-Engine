#pragma once
#include "Ember.h"

namespace Ember
{
	struct WebRecord;
	std::vector<WebRecord> ReadWebHistory(const nlohmann::json& row);
	std::string WebConnection(const Profile& profile);
	bool SupportsWeb(const Profile& profile);
	bool PublicWebQuery(std::string_view query);
	bool PublicWebUrl(std::string_view url);
	void ReadWebSources(const nlohmann::json& data, Result& result);
	Request WebRequest(const std::string& query);
	std::string EncodeWeb(const Profile& profile, const std::string& query);
}
