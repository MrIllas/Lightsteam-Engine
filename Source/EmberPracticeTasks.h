#pragma once
#include "EmberTrial.h"
#include "EmberVault.h"

// Finds messages of earlier chats that can be repeated in practice.
namespace Ember
{
	struct ChatMessage
	{
		std::string archive; // Empty for the open conversation.
		size_t turn = 0;
		std::string request, model;
		std::time_t sent = 0;
		uint64_t tokens = 0;
		std::optional<double> cost;
	};

	// Leaves out images, attachments, automatic continuations and anything that may contain a secret.
	std::vector<ChatMessage> FindChatMessages(const Vault& vault);
	TrialTask LoadChatTask(const Vault& vault, const ChatMessage& message);
}
