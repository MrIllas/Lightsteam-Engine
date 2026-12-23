#pragma once
#include "Ember.h"
#include <ctime>

namespace Ember
{
	// Compaction assumes this window when neither the provider nor the user supplies one.
	constexpr uint64_t FallbackWindow = 8192;

	// What occupied the context after a chat's last successful request, including its reply.
	struct ContextUsage
	{
		std::vector<ContextItem> items;
		bool exact = false; // The provider reported the total. Item sizes are always estimates.
		std::time_t measured = 0;

		uint64_t Total() const;
		uint64_t Total(ContextKind kind) const;
	};

	// The largest request before compaction. Leaves room for the reply.
	uint64_t AutomaticThreshold(const Profile& profile);
	// The saved threshold when it is lower than the automatic one.
	uint64_t CompactionThreshold(const Profile& profile);

	// Call these while assembling a request, once the matching text or files are in place.
	void RecordContext(Request& request, ContextKind kind, const std::string& name, size_t bytes);
	void RecordAttachment(Request& request, const std::string& name, size_t textBytes, size_t firstAttachment);
	// Adds the tools, then attributes all unrecorded text to the system prompt or messages.
	void MeasureContext(Request& request);

	// Fits the estimates to the provider's totals and adds the reply to the messages.
	ContextUsage CompleteContext(std::vector<ContextItem> items, const Result& result);

	const char* ContextLabel(ContextKind kind);
	std::string ShortTokenCount(uint64_t value);
}
