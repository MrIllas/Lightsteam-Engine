#pragma once
#include "EmberActions.h"
#include <string>
#include <vector>

namespace Ember
{
	// Extra advice added to editor errors that contain the matching text.
	struct ErrorAdvice
	{
		std::string match, advice;
		bool operator==(const ErrorAdvice&) const = default;
	};

	// Everything about Ember that can be tuned without changing the model. The defaults are Ember's
	// normal behavior. Permissions, approvals and the safety rules are not part of it.
	struct Harness
	{
		std::string engineGuide, projectGuide, workGuide; // Replaces the built-in text. Empty keeps it.
		std::string rules;
		ToolGroups toolGroups; // Selected before the first request.
		bool overview = false; // Describes the scene and assets in the first request.
		std::vector<ErrorAdvice> advice;
		std::string review; // Checked once before finishing work that used the editor.
		int resultBytes = 16384; // Longest editor result sent to the model.
		int referenceShare = 50; // Percentage of the free context offered to documentation.

		bool operator==(const Harness&) const = default;
		std::string Advise(std::string_view error) const;
	};

	struct HarnessChange
	{
		std::string part, before, after;
	};

	// Lists only the parts that differ. Built-in text is shown in full.
	std::vector<HarnessChange> CompareHarness(const Harness& before, const Harness& after);
	Json SaveHarness(const Harness& harness); // Only the parts that differ from the defaults.
	Harness ReadHarness(const Json& data); // Throws when anything is unknown, invalid or too large.
	Json HarnessSchema();
}
