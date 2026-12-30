#pragma once
#include "BackgroundJobManager.h"
#include <memory>
#include <string>
#include <stop_token>
#include <vector>

namespace Ember::ChatGPT
{
	struct Account
	{
		std::string id, label;
		bool signedIn = false, enabled = false;
	};

	// Only public account labels and opaque local IDs leave the credential store.
	std::vector<Account> Accounts();
	std::string AccessToken(const std::string& id, std::stop_token stop);

	struct Login
	{
		Login(std::string id, bool signOut);
		Login(Login&&) = delete;
		std::string account, message;
		bool welcome = false;
		BackgroundJob<void> worker;
	};
}
