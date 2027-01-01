#pragma once
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>

namespace Ember
{
	inline constexpr const char* requestTimeout = "Request timed out. Check the server or increase the timeout.";

	struct Profile;
	std::string ValidateEndpoint(const Profile& profile);

	// Called on a request worker. An empty body selects GET (model discovery).
	void Http(const Profile& profile, const std::string& key, const std::string& path, const std::string& body, std::stop_token stop,
		unsigned& status, const std::function<void(std::string_view)>& consume, const std::string& contentType = "application/json",
		std::string_view sessionId = {}, const std::function<void()>& onSent = {});

	// Token and revocation forms are sent only to OpenAI's authentication origin.
	std::string OpenAIForm(const std::string& path, const std::string& body, std::stop_token stop, unsigned& status);

	// Fetches a public file over HTTPS on a worker thread. Sends no key, cookies or user data.
	std::string HttpDownload(const std::string& host, const std::string& path, std::stop_token stop);
}
