#pragma once
#include "EmberPractice.h"
#include <string>

namespace Ember
{
	// The log of one practice run in Markdown. The name says which harness and try it was, such as "Current run 1".
	// The result is separate, because a failed attempt is logged but never becomes part of the run.
	std::string PracticeLog(const TrialTask& task, const std::string& name, const TrialResult& result, const PracticeRun& run);
}
