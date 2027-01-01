#pragma once
#include "EmberApprovals.h"
#include "EmberPractice.h"

namespace Ember
{
	// Never mentions the harness, so the judge cannot favor one.
	Request JudgeRequest(
		const TrialTask& task, const TrialResult& result, Permissions allowed = Access::defaults, const Approvals& approvals = {});
	Evaluation ReadJudgement(const Result& reply);

	Request FinalRequest(const PracticeReport& report, size_t bytes);
	std::string ReadFinal(const Result& reply);

	// Shows the raw practice results of the best harness so far. Held-back requests are left out.
	Request SuggestionRequest(const PracticeReport& report, size_t best, size_t bytes, const std::string& rejected);
	// Exactly one change on top of the best harness. Throws when it is invalid, repeated or copies a request.
	HarnessCandidate ReadSuggestion(const Result& reply, const PracticeReport& report, size_t best);
	bool CopiesRequest(const std::string& text, const PracticeReport& report);
}
