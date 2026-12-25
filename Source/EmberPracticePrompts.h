#pragma once
#include "EmberPractice.h"

// The two model requests of self-optimization: judging a result and suggesting one change.
namespace Ember
{
	// Never mentions the harness, so the judge cannot favor one.
	Request JudgeRequest(const TrialTask& task, const TrialResult& result);
	struct Judgement
	{
		double score = 0;
		std::string reason;
	};
	Judgement ReadJudgement(const Result& reply); // Throws when the reply has no valid score or no reason.

	// Shows the raw practice results of the best harness so far. Held-back requests are left out.
	Request SuggestionRequest(const PracticeReport& report, size_t best, size_t bytes, const std::string& rejected);
	// Exactly one change on top of the best harness. Throws when it is invalid, repeated or copies a request.
	HarnessCandidate ReadSuggestion(const Result& reply, const PracticeReport& report, size_t best);
	bool CopiesRequest(const std::string& text, const PracticeReport& report);
}
