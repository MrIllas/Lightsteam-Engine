#pragma once
#include "Ember.h"
#include <functional>
#include <stop_token>

namespace Ember::ClaudeCode
{
	// Runs on a ModuleAI worker. A null request only checks the CLI and its login.
	void Run(const Profile& profile, const Request* request, bool login, std::stop_token stop, Result& result,
		const std::function<void(RequestPhase)>& progress, const std::function<void(const std::string&)>& text);

	void CheckAccount(const nlohmann::json& status);
	// Reads the reply to an initialize request. Empty when the client reports no models.
	Models ReadModels(const nlohmann::json& message);
	std::string Input(const Request& request);
	void ReadResult(const nlohmann::json& message, const Request& request, Result& result);
}
