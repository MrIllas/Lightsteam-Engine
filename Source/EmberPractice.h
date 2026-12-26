#pragma once
#include "EmberTrial.h"
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

// Scores of an Evolve Ember run and the rules that decide which harness wins.
namespace Ember
{
	size_t HeldBackCount(size_t requests); // A third, at least one. A single request is only practised.

	enum class Metric
	{
		Result,
		AI,
		Engine
	};

	struct Finding
	{
		std::string owner, severity, feature, issue, evidence, fix, impact;
	};

	struct Evaluation
	{
		std::optional<double> resultScore, aiScore, engineScore;
		std::string resultReason, aiReason, engineReason;
		std::vector<Finding> findings;
	};

	struct PracticeRun
	{
		TrialResult result;
		std::optional<double> checkScore;
		std::string checkReason;
		Evaluation evaluation;
		std::map<Metric, double> overrides;
		std::string log;

		std::optional<double> Score(Metric metric = Metric::Result) const;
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

		void HoldBack(std::mt19937& random);
		bool HoldsBack() const; // False for a single request, which nothing can confirm.
		HarnessComparison Compare(size_t base, size_t candidate, bool heldBack, Metric metric = Metric::Result) const;
		std::optional<double> Average(size_t candidate, size_t task, Metric metric = Metric::Result) const;
		size_t Best() const; // Best in practice. 0 when nothing beats the current harness.
		// Why this harness cannot be applied. Empty when it can.
		std::string Blocker(size_t candidate) const;
		bool LowConfidence() const;
		size_t Usable(bool heldBack) const;
	};

	// Valid and short folder names for the requests, in the same order and all different.
	std::vector<std::string> RequestFolders(const std::vector<PracticeTask>& tasks);
	std::string PracticeExcerpt(const std::string& text, size_t limit);

	// Facts the AI evaluator cannot argue with. Nothing for requests without automatic checks.
	std::optional<double> MeasuredScore(const TrialTask& task, const TrialResult& result, std::string& reason);
	double LimitScore(double score, const TrialResult& result); // 40 at most when something measurably failed.
}
