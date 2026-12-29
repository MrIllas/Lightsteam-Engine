#pragma once
#include "EmberApprovals.h"
#include "EmberTrial.h"
#include <functional>
#include <stop_token>

// Prepares the disposable folders of practice runs and starts their hidden editors. Blocks, so call it from a worker thread.
namespace Ember
{
	struct TrialSetup
	{
		fs::path project; // The user's open project. Only read.
		std::string scenePath; // Scene open in the editor.
		fs::path preferences;
		Profile profile; // Model, account and practice effort selected at Start.
		Approvals approvals;
		bool trustInstructions = false;
		std::string workerSession;
		int workerLimit = 3;
		Json workerSettings = Json::object();
	};

	class TrialRunner
	{
	public:
		// Copies the project once, so later edits cannot change the comparison.
		explicit TrialRunner(TrialSetup setup);
		~TrialRunner(); // Also removes the files kept from its runs.
		TrialRunner(const TrialRunner&) = delete;
		TrialRunner& operator=(const TrialRunner&) = delete;

		TrialResult Run(TrialRequest request, std::stop_token stop) const;

	private:
		void StagePreferences(const fs::path& target) const;
		void StageProject(const TrialTask& task, const fs::path& target) const;
		void KeepFiles(const TrialTask& task, const fs::path& project, TrialResult& result) const;

		TrialSetup setup;
		fs::path directory;
	};

	// Keeps the copy until the returned function is released.
	std::function<TrialResult(TrialRequest, std::stop_token)> StartPracticeEditors(const TrialSetup& setup);

	// Everything inside the copy is allowed, except what the user denied and what reaches outside the copy.
	bool DeniedInPractice(const Approvals& approvals, std::string_view key);
	Json TrialApprovals(const Approvals& approvals);
	Json TrialPreferences(Json data, const TrialSetup& setup);
}
