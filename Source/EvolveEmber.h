#pragma once
#include "EmberPractice.h"
#include "EmberPracticeFiles.h"
#include "EmberTrialRunner.h"
#include "ModuleAI.h"
#include <chrono>
#include <deque>
#include <functional>
#include <future>
#include <thread>

// Evolve Ember: practises requests with the current harness, lets a model suggest changes one at a time
// and keeps what measurably helps. It never changes the model and applies nothing by itself.
namespace Ember
{
	struct EvolveEmberOptions
	{
		std::string profile; // Being tuned.
		std::string judge; // Suggests changes and scores results.
		std::optional<std::string> effort, judgeEffort; // Only for the practice. Missing uses the profile's effort.
		std::vector<TrialTask> tasks;
		int suggestions = 3;
		int repeats = 2; // Runs of each request with each harness.
		uint64_t tokenLimit = 4000000;
		double costLimit = 0; // USD. 0 is unlimited.
		uint64_t tokensPerRun = 72000; // First guess, replaced by measurements.
		std::optional<double> costPerRun;
		bool delegation = true;
	};

	struct PracticeEstimate
	{
		int runs = 0;
		uint64_t tokens = 0;
		std::optional<double> cost;
	};
	PracticeEstimate EstimatePractice(const EvolveEmberOptions& options);
	bool PracticeUsesApi(const Profile* profile);

	using PracticeRunner = std::function<TrialResult(TrialRequest, std::stop_token)>;
	using PracticeStarter = std::function<PracticeRunner(const TrialSetup&)>; // Called on a worker thread.
	// Prepares the files of a finished run for the project. Called on a worker thread.
	using PracticeStager = std::function<PracticeFiles::Staged(const fs::path& project, const PracticeFiles::Work& run)>;

	class EvolveEmber
	{
	public:
		enum class Phase
		{
			Idle,
			Preparing,
			Practicing,
			Suggesting,
			FinalTest,
			Evaluating,
			Saving,
			Finished
		};

		EvolveEmber(ModuleAI& ai, PracticeStarter starter, PracticeStager stager);
		~EvolveEmber();

		// Returns an error, or nothing when the run started.
		std::string Start(EvolveEmberOptions options, const fs::path& project, const std::string& scenePath);
		std::string TestHeldBack(size_t candidate); // For a harness that became the best after its scores were edited.
		void Stop();
		void Update();
		void Shutdown(); // Waits for the practice editors to close and saves the finished runs.

		Phase GetPhase() const { return phase; }
		bool Running() const { return phase != Phase::Idle && phase != Phase::Finished; }
		bool Stopping() const { return stopping; }
		const std::string& SavedFolder() const { return savedFolder; } // What Ember made. Empty until the first run is in the project.
		const std::string& SavedNotes() const { return savedNotes; }
		const std::string& Message() const { return message; }
		std::string Status() const;
		std::pair<int, int> Progress() const; // Finished and planned runs of the current phase.
		const Usage& Spent() const { return spent; }
		const EvolveEmberOptions& Options() const;
		const Profile& Tuned() const { return tuned; }
		const Profile& Coach() const { return judge; } // Suggests changes and scores results.
		const PracticeReport& Report() const { return report; }
		void SetScore(size_t candidate, size_t task, size_t run, std::optional<double> score, Metric metric = Metric::Result);
		const std::string& FinalPatch() const;
		const std::string& FinalPath() const;
		void Regenerate();
		std::string Apply(size_t candidate);

		std::chrono::milliseconds retryDelay{10000};

	private:
		using Clock = std::chrono::steady_clock;

		struct Item
		{
			size_t candidate = 0, task = 0, run = 0;
			int attempts = 0;
			Clock::time_point ready{};
		};
		struct Work
		{
			Item item;
			std::future<TrialResult> result;
			std::stop_source stop;
		};
		struct Judging
		{
			Item item;
			Job job;
		};

		void Queue(size_t candidate, bool heldBack);
		void Dispatch();
		bool Affordable(int runs) const;
		int ReservedRuns() const;
		uint64_t TokensPerRun() const; // Measured average, or the first guess.
		uint64_t RunLimit() const; // Most tokens the next run may use. 0 is unlimited.
		void CollectWork();
		void Collect(const Item& item, TrialResult result);
		void CollectJudgements();
		void Judge(Item item);
		void Skip(size_t task, const std::string& reason);
		void Retry(Item item, std::deque<Item>& queue, const std::string& reason);
		void ReachLimit();
		void Suggest();
		void CollectSuggestion();
		void Advance();
		void AdvancePractice();
		void NextSuggestion();
		void BeginFinalTest(size_t candidate);
		std::string RunName(const Item& item) const; // Such as "Suggestion 2 run 1".
		std::string RunFolder(const Item& item) const; // Holds the runs of one request in this practice.
		void SaveLog(const Item& item, const TrialResult& result);
		void KeepFiles(const Item& item, const TrialResult& result);
		void SaveFiles();
		void PublishFiles();
		void Evaluate();
		void CollectFinal();
		void WriteReport(const std::string& path, const std::string& text);
		void SaveFinal();
		void SaveComparisons(const Item& baseline);
		void Finish(const std::string& text);
		Usage JobUsage(const Job& job) const;
		bool Idle() const;
		bool ProfilesChanged() const;
		bool AccessChanged() const;
		void Prepare();
		size_t Capacity() const;
		PracticeRun& RunOf(const Item& item);
		std::string Conclusion() const;

		ModuleAI& ai;
		PracticeStarter starter;
		PracticeStager stager;
		EvolveEmberOptions options;
		Profile tuned, judge;
		TrialSetup setup;
		PracticeReport report;
		Phase phase = Phase::Idle;
		std::string message;
		bool stopping = false;
		bool limited = false; // The current phase cannot finish within the limits.
		bool shortened = false; // Something was left out because of the limits.
		std::vector<std::pair<std::string, Job>> planChecks;
		std::future<PracticeRunner> preparation;
		PracticeRunner runner;
		std::deque<Item> waiting, unjudged;
		std::vector<Work> working;
		std::vector<Judging> judging;
		std::string session; // Start time, which names the folder of this practice.
		std::vector<std::string> requestFolders;
		std::deque<PracticeFiles::Work> unsaved; // Finished runs that the project does not have yet.
		std::future<PracticeFiles::Staged> saving; // The first unsaved run.
		std::string savedFolder, savedNotes;
		Permissions allowed = 0;
		Job finalJob;
		std::map<std::string, size_t> savedReports;
		std::string review, finalPatch, finalPath;
		uint64_t reserve = 0;
		double reserveCost = 0;
		Job suggestion;
		std::string rejection;
		int suggestionAttempts = 0, suggestionsUsed = 0;
		Clock::time_point suggestionReady{};
		size_t practicing = 0; // Candidate of the current phase.
		size_t improving = 0; // Candidate the suggestion builds on.
		int finishedRuns = 0, measuredRuns = 0;
		Usage spent, measured; // Everything, and only the practice runs with their judgements.
		std::mt19937 random{std::random_device{}()};
	};
}
