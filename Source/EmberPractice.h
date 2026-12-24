#pragma once
#include "EmberTrial.h"
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

// Scores of a self-optimization run and the rules that decide which harness wins.
namespace Ember
{
	inline constexpr int practiceRepeats = 2; // Runs of each request with each harness.
	inline constexpr size_t fewestRequests = 6;

	struct PracticeRun
	{
		TrialResult result;
		std::optional<double> score; // 0 to 100, given by Ember.
		std::string reason;
		std::optional<double> userScore; // Always replaces Ember's score.

		std::optional<double> Score() const { return userScore ? userScore : score; }
	};

	struct PracticeTask
	{
		TrialTask task;
		bool heldBack = false; // Never shown to the model that suggests changes.
		std::string skipped; // Why the request no longer fits the project.
	};

	struct HarnessCandidate
	{
		std::string idea;
		Harness harness;
		std::map<size_t, std::vector<PracticeRun>> runs; // By request.
		bool practiced = false, tested = false; // Finished the practice and held-back requests.
	};

	struct HarnessComparison
	{
		double before = 0, after = 0; // Average scores of the requests that both harnesses finished.
		double tokensBefore = 0, tokensAfter = 0; // Average per run.
		size_t requests = 0;

		// At least 5 points better, or as good with 20% fewer tokens.
		bool Better() const;
	};

	struct PracticeReport
	{
		std::vector<PracticeTask> tasks;
		std::vector<HarnessCandidate> candidates; // The first one is the harness in use at the start.

		void HoldBack(std::mt19937& random); // A third of the requests, at least two.
		HarnessComparison Compare(size_t base, size_t candidate, bool heldBack) const;
		std::optional<double> Average(size_t candidate, size_t task) const;
		size_t Best() const; // Best in practice. 0 when nothing beats the current harness.
		// Why this harness cannot be applied. Empty when it can.
		std::string Blocker(size_t candidate) const;
		bool LowConfidence() const;
		size_t Usable(bool heldBack) const;
	};

	// Valid and short folder names for the requests, in the same order and all different.
	std::vector<std::string> RequestFolders(const std::vector<PracticeTask>& tasks);

	// Facts the model cannot argue with. Bundled tasks need nothing else, other requests also get a judge.
	std::optional<double> MeasuredScore(const TrialTask& task, const TrialResult& result, std::string& reason);
	double LimitScore(double score, const TrialResult& result); // 40 at most when something measurably failed.
}
