#pragma once
#include "EmberActions.h"
#include <string>
#include <vector>

// Judges a finished practice run from its scene, files and answer. Uses scene data only, never live objects.
namespace Ember::TrialChecks
{
	struct Outcome
	{
		std::string name, detail;
		bool passed = false;
	};

	struct Evidence
	{
		Json before, after; // Lists of saved objects.
		std::string answer;
		std::function<std::string(const std::string&)> read; // Project file text. Throws when missing.
	};

	// Checks of type "compiles" and "play" need the editor and are handled by the trial.
	bool NeedsEditor(const Json& check);
	Outcome Evaluate(const Json& check, const Evidence& evidence);
	std::string Name(const Json& check);
	// Every saved object whose name matches. The pattern may contain *.
	std::vector<Json> Find(const Json& objects, const std::string& pattern);
	std::string DescribeChanges(const Json& before, const Json& after, size_t limit);
	// Problems that were still present when the model stopped working.
	std::vector<std::string> RemainingFailures(const std::vector<Step>& steps);
}
