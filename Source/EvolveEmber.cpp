#include "EvolveEmber.h"
#include "EmberPracticeLog.h"
#include "EmberPracticePrompts.h"
#include "EmberPricing.h"
#include "EmberProtocol.h"
#include "GameConfig.h"
#include <algorithm>
#include <ctime>
#include <format>
#include <limits>
#include <stdexcept>

namespace Ember
{
	namespace
	{
		constexpr int attemptLimit = 3;
		constexpr size_t parallelRuns = 2; // Cloud providers. A local server answers one request at a time.
		constexpr size_t defaultTraceBytes = 96000, smallestTraceBytes = 12000, largestTraceBytes = 160000;

		uint64_t ReviewTokens(int runs, uint64_t limit)
		{
			const uint64_t maximum = limit ? std::clamp<uint64_t>(limit / 10, 4096, 24000) : 24000;
			return std::clamp<uint64_t>(3000 + 300ull * runs, 4096, maximum);
		}

		std::string TimeLabel()
		{
			const int64_t now = std::time(nullptr);
			std::tm local{};
			char text[32]{};
			localtime_s(&local, &now);
			std::strftime(text, sizeof(text), "%Y-%m-%d %H.%M.%S", &local);
			return text;
		}

		size_t TraceBytes(const Profile& profile)
		{
			const uint64_t window = profile.ContextWindow();
			// About half of the window. The rest holds the guides, the schema and the answer.
			return window ? std::clamp(size_t(window * 2), smallestTraceBytes, largestTraceBytes) : defaultTraceBytes;
		}
	}

	bool PracticeUsesApi(const Profile* profile)
	{
		return profile && !Local(profile->provider) && !UsesPlan(profile->provider);
	}

	PracticeEstimate EstimatePractice(const EvolveEmberOptions& options)
	{
		PracticeEstimate estimate;
		if (options.tasks.empty())
			return estimate;
		const size_t heldBack = HeldBackCount(options.tasks.size());
		const size_t practice = options.tasks.size() - heldBack;
		estimate.runs = int(options.repeats * (practice * (1 + options.suggestions) + heldBack * 2));
		estimate.tokens = estimate.runs * options.tokensPerRun + ReviewTokens(estimate.runs, options.tokenLimit);
		if (options.costPerRun)
		{
			estimate.cost = double(estimate.tokens) / std::max<uint64_t>(1, options.tokensPerRun) * *options.costPerRun;
		}
		return estimate;
	}

	EvolveEmber::EvolveEmber(ModuleAI& module, PracticeStarter start, PracticeStager stage)
		: ai(module), starter(std::move(start)), stager(std::move(stage))
	{
	}

	EvolveEmber::~EvolveEmber()
	{
		Shutdown();
	}

	const EvolveEmberOptions& EvolveEmber::Options() const
	{
		return options;
	}

	const std::string& EvolveEmber::FinalPatch() const
	{
		return finalPatch;
	}

	const std::string& EvolveEmber::FinalPath() const
	{
		return finalPath;
	}

	std::string EvolveEmber::Start(EvolveEmberOptions next, const fs::path& project, const std::string& scenePath)
	{
		if (Running())
			return "Ember is already practising.";
		if (!ai.IsEnabled())
			return "Enable Ember first.";
		if (next.tasks.empty())
			return "Choose at least one request.";
		if (next.repeats < 1 || next.suggestions < 1)
			return "Choose at least one try and one change.";
		const std::vector<Ember::Profile>& profiles = ai.Profiles();
		const std::vector<Ember::Profile>::const_iterator target = std::ranges::find(profiles, next.profile, &Profile::id);
		const std::vector<Ember::Profile>::const_iterator coach = std::ranges::find(profiles, next.judge, &Profile::id);
		if (target == profiles.end() || coach == profiles.end())
			return "Choose saved profiles.";
		for (const Ember::Profile* profile : {&*target, &*coach})
		{
			if (profile->model.empty())
				return "Choose a model for the profile " + profile->name + ".";
			if (PracticeUsesApi(profile) && !profile->hasKey)
				return "Add an API key to the profile " + profile->name + ".";
		}
		if (!ai.skills.agents.empty() && !ai.skills.projectTrusted)
			return "Review AGENTS.md under Project Settings first.";
		if (ai.skills.textOnly)
			return "Turn off Text only under Skills. Practice needs editor tools.";
		options = std::move(next);
		tuned = *target;
		judge = *coach;
		if (!PracticeUsesApi(&tuned))
			options.costPerRun.reset();
		if (!PracticeUsesApi(&tuned) && !PracticeUsesApi(&judge))
			options.costLimit = 0;
		if (options.effort)
			tuned.SetEffort(*options.effort);
		if (options.judgeEffort)
			judge.SetEffort(*options.judgeEffort);
		allowed = ai.GetPermissions();
		reserve = ReviewTokens(EstimatePractice(options).runs, options.tokenLimit);
		if (judge.ContextWindow())
		{
			reserve = std::min(reserve, judge.ContextWindow());
		}
		reserveCost = 0;
		if (const std::shared_ptr<const Ember::PriceList> prices = ai.Prices(judge.provider);
			PracticeUsesApi(&judge) && prices && prices->contains(judge.model))
		{
			const Ember::Rates& rates = prices->at(judge.model).base;
			reserveCost = (rates.input * (reserve - std::min<uint64_t>(reserve, 2048)) + rates.output * 2048) / 1e6;
		}
		review.clear();
		finalPatch.clear();
		savedReports.clear();
		finalPath.clear();
		report = {};
		for (Ember::TrialTask& task : options.tasks)
		{
			report.tasks.push_back({std::move(task)});
		}
		options.tasks.clear();
		report.HoldBack(random);
		requestFolders = RequestFolders(report.tasks);
		session = TimeLabel();
		const std::string stamp = session;
		for (int i = 2; fs::exists(project / PracticeFiles::folder / session); ++i)
		{
			session = std::format("{} ({})", stamp, i);
		}
		savedFolder.clear();
		savedNotes.clear();
		const Ember::Harness* current = ai.FindHarness(tuned);
		report.candidates.push_back({"Current harness", current ? *current : Harness{}});
		setup = {project, scenePath, ai.Preferences(), tuned, ai.GetApprovals(), ai.skills.projectTrusted};
		setup.workerSession = ai.workerCapacity.Session();
		setup.workerLimit = options.delegation ? ai.skills.concurrency : 0;
		setup.workerSettings = ai.skills.WorkerSettings(true);
		spent = measured = {};
		measuredRuns = finishedRuns = suggestionsUsed = 0;
		message.clear();
		stopping = limited = shortened = false;
		phase = Phase::Preparing;
		runner = {};
		// Check both roles before spending any tokens. A shared profile only needs one check.
		if (UsesPlan(tuned.provider))
			planChecks.emplace_back(tuned.name, ai.Test(tuned));
		if (UsesPlan(judge.provider) && judge.id != tuned.id)
			planChecks.emplace_back(judge.name, ai.Test(judge));
		return {};
	}

	bool EvolveEmber::ProfilesChanged() const
	{
		const std::vector<Ember::Profile>& profiles = ai.Profiles();
		for (const Ember::Profile* selected : {&tuned, &judge})
		{
			const std::vector<Ember::Profile>::const_iterator saved = std::ranges::find(profiles, selected->id, &Profile::id);
			if (saved == profiles.end() || !SameConnection(*saved, *selected) || saved->model != selected->model)
			{
				return true;
			}
		}
		return false;
	}

	bool EvolveEmber::AccessChanged() const
	{
		if (ai.skills.textOnly || (allowed & ~ai.GetPermissions()))
			return true;
		if (setup.trustInstructions && !ai.skills.projectTrusted)
			return true;
		if (options.delegation)
		{
			if (setup.workerLimit != ai.skills.concurrency)
				return true;
			if (setup.workerSettings != ai.skills.WorkerSettings(true))
				return true;
		}
		for (const Ember::ApprovalRule& rule : approvalRules)
		{
			if (DeniedInPractice(ai.GetApprovals(), rule.key) && !DeniedInPractice(setup.approvals, rule.key))
				return true;
		}
		return false;
	}

	std::string EvolveEmber::TestHeldBack(size_t candidate)
	{
		if (phase != Phase::Finished || !runner)
			return "Start a new run first.";
		if (ProfilesChanged())
			return "A practice model or connection changed. Start a new practice.";
		if (AccessChanged())
			return "Permissions or delegation changed. Start a new practice.";
		if (candidate >= report.candidates.size() || !report.candidates[candidate].practiced)
			return "Its practice did not finish.";
		stopping = limited = shortened = false;
		message.clear();
		BeginFinalTest(candidate);
		return {};
	}

	void EvolveEmber::Stop()
	{
		if (!Running() || stopping || phase == Phase::Saving)
			return;
		stopping = true;
		for (std::pair<std::string, std::shared_ptr<Ember::Operation>>& check : planChecks)
			check.second->Cancel();
		preparation.Cancel();
		waiting.clear();
		unjudged.clear();
		for (Ember::EvolveEmber::Work& work : working)
		{
			work.result.Cancel();
		}
		for (Ember::EvolveEmber::Judging& item : judging)
		{
			item.job->Cancel();
		}
		if (suggestion)
			suggestion->Cancel();
		if (finalJob)
		{
			finalJob->Cancel();
		}
	}

	void EvolveEmber::Shutdown()
	{
		Stop();
		planChecks.clear();
		preparation.Reset();
		for (Ember::EvolveEmber::Work& work : working)
		{
			work.result.Wait();
		}
		CollectWork();
		while (!unsaved.empty())
		{
			if (saving.Valid())
				saving.Wait();
			SaveFiles();
		}
		judging.clear();
		suggestion.reset();
		finalJob.reset();
		if (stopping && !report.candidates.empty())
		{
			Finish("Stopped.");
		}
		phase = Phase::Idle;
		runner = {}; // Removes the project copies.
	}

	std::string EvolveEmber::Status() const
	{
		if (stopping && Running())
			return "Stopping...";
		switch (phase)
		{
			case Phase::Preparing:
				return planChecks.empty() ? "Copying the project..." : "Checking subscription sign-in...";
			case Phase::Practicing:
				return practicing ? std::format("Practising with suggestion {} of {}", suggestionsUsed, options.suggestions)
								  : "Practising with the current harness";
			case Phase::Suggesting:
				return std::format("Looking for improvement {} of {}", suggestionsUsed + 1, options.suggestions);
			case Phase::FinalTest:
				return "Testing the winner on the held-back requests";
			case Phase::Evaluating:
				return "Writing the final evaluation...";
			case Phase::Saving:
				return std::format("Adding the last runs to {}...", PracticeFiles::folder);
			default:
				return message;
		}
	}

	std::pair<int, int> EvolveEmber::Progress() const
	{
		return {finishedRuns, finishedRuns + int(waiting.size() + working.size() + unjudged.size() + judging.size())};
	}

	size_t EvolveEmber::Capacity() const
	{
		return Local(tuned.provider) || Local(judge.provider) ? 1 : parallelRuns;
	}

	bool EvolveEmber::Idle() const
	{
		return waiting.empty() && unjudged.empty() && working.empty() && judging.empty();
	}

	PracticeRun& EvolveEmber::RunOf(const Item& item)
	{
		return report.candidates[item.candidate].runs.at(item.task).at(item.run);
	}

	void EvolveEmber::Prepare()
	{
		if (!preparation.Valid())
		{
			bool pending = false;
			for (const std::pair<std::string, std::shared_ptr<Ember::Operation>>& nameEntry : planChecks)
			{
				const std::string& name = nameEntry.first;
				const std::shared_ptr<Ember::Operation>& job = nameEntry.second;
				if (stopping)
					break;
				if (!job->Done())
				{
					pending = true;
					continue;
				}
				const std::string& error = job->GetResult().error;
				if (!error.empty())
				{
					message = "Check the connection for " + name + ". " + error;
					Stop();
					break;
				}
			}
			if (pending && !stopping)
				return;
			planChecks.clear();
			if (stopping)
			{
				// No request ran. Leave the project free of empty practice reports.
				if (message.empty())
					message = "Stopped.";
				stopping = false;
				phase = Phase::Finished;
				return;
			}
			preparation = BackgroundJobManager::Instance().Start("Preparing Ember practice", [starter = starter, setup = setup](std::stop_token)
			{
				BackgroundJobManager::ThrowIfCancelled();
				return starter(setup);
			});
		}
		if (!preparation.Ready())
			return;
		try
		{
			runner = preparation.Get();
		}
		catch (const BackgroundJobCancelled&)
		{
			Finish(message.empty() ? "Stopped." : message);
			return;
		}
		catch (const std::exception& e)
		{
			Finish(std::string("The project could not be copied. ") + e.what());
			return;
		}
		phase = Phase::Practicing;
		practicing = 0;
		finishedRuns = 0;
		if (!stopping)
			Queue(0, false); // Stop may come while the project is copied.
	}

	void EvolveEmber::Update()
	{
		if (!Running())
			return;
		SaveFiles();
		if (phase == Phase::Saving)
		{
			if (unsaved.empty())
				phase = Phase::Finished;
			return;
		}
		if (!ai.IsEnabled() && !stopping)
		{
			Stop();
			message = "Stopped because Ember was disabled.";
		}
		if (!stopping && ProfilesChanged())
		{
			Stop();
			message = "Stopped because a practice model or connection changed. Start a new practice.";
		}
		if (!stopping && AccessChanged())
		{
			Stop();
			message = "Stopped because permissions or delegation changed. Start a new practice.";
		}
		if (phase == Phase::Evaluating)
		{
			CollectFinal();
			return;
		}
		if (phase == Phase::Preparing)
		{
			Prepare();
			if (phase != Phase::Practicing)
				return;
		}
		CollectWork();
		CollectJudgements();
		if (phase == Phase::Suggesting)
			CollectSuggestion();
		if (stopping)
		{
			if (Idle() && !suggestion)
				Finish(message.empty() ? "Stopped." : message);
			return;
		}
		Dispatch();
		if (phase == Phase::Suggesting && !suggestion && Clock::now() >= suggestionReady)
			Suggest();
		if (Idle() && phase != Phase::Suggesting)
			Advance();
	}

	void EvolveEmber::Queue(size_t candidate, bool heldBack)
	{
		std::map<uint64_t, std::vector<Ember::PracticeRun>>& runs = report.candidates[candidate].runs;
		// Alternating the requests spreads provider changes over all of them.
		for (size_t run = 0; run < size_t(options.repeats); ++run)
		{
			for (size_t task = 0; task < report.tasks.size(); ++task)
			{
				if (report.tasks[task].heldBack != heldBack || !report.tasks[task].skipped.empty())
					continue;
				runs[task].resize(options.repeats);
				waiting.push_back({candidate, task, run});
			}
		}
	}

	bool EvolveEmber::Affordable(int runs) const
	{
		if (options.tokenLimit && spent.total + reserve + runs * TokensPerRun() > options.tokenLimit)
		{
			return false;
		}
		if (options.costLimit <= 0)
			return true;
		const double cost = measuredRuns && measured.cost ? *measured.cost / measuredRuns : options.costPerRun.value_or(0);
		return spent.cost.value_or(0) + reserveCost + runs * cost <= options.costLimit;
	}

	uint64_t EvolveEmber::TokensPerRun() const
	{
		return measuredRuns ? measured.total / measuredRuns : options.tokensPerRun;
	}

	uint64_t EvolveEmber::RunLimit() const
	{
		double left = std::numeric_limits<double>::max();
		if (options.tokenLimit)
		{
			left = double(options.tokenLimit) - double(spent.total) - double(reserve);
		}
		if (options.costLimit > 0 && spent.cost && *spent.cost > 0)
		{
			left = std::min(left, (options.costLimit - reserveCost - *spent.cost) / *spent.cost * double(spent.total));
		}
		if (left == std::numeric_limits<double>::max())
			return 0;
		// The final test and the runs in progress keep their share.
		left -= double(TokensPerRun()) * double(ReservedRuns() + working.size());
		return uint64_t(std::max(1., left));
	}

	int EvolveEmber::ReservedRuns() const
	{
		return phase == Phase::FinalTest ? 0 : int(report.Usable(true)) * options.repeats * 2;
	}

	void EvolveEmber::Dispatch()
	{
		const std::chrono::steady_clock::time_point now = Clock::now();
		while (!unjudged.empty() && working.size() + judging.size() < Capacity() && unjudged.front().ready <= now)
		{
			Ember::EvolveEmber::Item item = unjudged.front();
			unjudged.pop_front();
			Judge(item);
		}
		while (!waiting.empty() && working.size() + judging.size() < Capacity() && waiting.front().ready <= now)
		{
			if (!Affordable(int(working.size()) + 1 + ReservedRuns()))
			{
				ReachLimit();
				return;
			}
			const Ember::EvolveEmber::Item item = waiting.front();
			waiting.pop_front();
			TrialRequest request;
			request.task = report.tasks[item.task].task;
			request.harness = report.candidates[item.candidate].harness;
			request.tokenLimit = RunLimit();
			Work work{item};
			work.result = BackgroundJobManager::Instance().Start("Running Ember practice",
				[runner = runner, request = std::move(request)](std::stop_token stop) mutable
			{
				BackgroundJobManager::ThrowIfCancelled();
				Ember::TrialResult result = runner(std::move(request), stop);
				if (result.status == TrialResult::Stopped)
				{
					BackgroundJobManager::ReportCancelled();
				}
				else if (result.status == TrialResult::Failed || result.status == TrialResult::ProviderFailed || !result.filesError.empty())
				{
					BackgroundJobManager::ReportFailure();
				}
				return result;
			});
			working.push_back(std::move(work));
		}
	}

	void EvolveEmber::ReachLimit()
	{
		limited = shortened = true;
		waiting.clear();
	}

	void EvolveEmber::CollectWork()
	{
		std::vector<std::pair<Item, TrialResult>> done;
		std::erase_if(working, [&](Work& work)
		{
			if (!work.result.Ready())
				return false;
			TrialResult result;
			try
			{
				result = work.result.Get();
			}
			catch (const BackgroundJobCancelled&)
			{
				result.status = TrialResult::Stopped;
			}
			catch (const std::exception& e)
			{
				result.error = e.what();
			}
			done.emplace_back(work.item, std::move(result));
			return true;
		});
		for (std::pair<Ember::EvolveEmber::Item, Ember::TrialResult>& itemEntry : done)
		{
			Ember::EvolveEmber::Item& item = itemEntry.first;
			Ember::TrialResult& result = itemEntry.second;
			Collect(item, std::move(result));
		}
	}

	void EvolveEmber::Collect(const Item& item, TrialResult result)
	{
		const Ember::Usage total = result.Total();
		spent.Add(total);
		ai.AddUsage(result.usage);
		KeepFiles(item, result);
		Ember::PracticeRun& run = RunOf(item);
		run.checkReason.clear();
		run.checkScore =
			result.status == TrialResult::Finished ? MeasuredScore(report.tasks[item.task].task, result, run.checkReason) : std::nullopt;
		SaveLog(item, result);
		if (stopping || !report.tasks[item.task].skipped.empty())
			return;
		if (result.status == TrialResult::Stopped)
		{
			// Only the token limit stops a run from inside. An unfinished run is never scored.
			ReachLimit();
			return;
		}
		if (result.status == TrialResult::Unusable)
		{
			Skip(item.task, result.error);
			return;
		}
		if (result.status != TrialResult::Finished)
		{
			Retry(item, waiting, result.error);
			return;
		}
		measured.Add(total);
		++measuredRuns;
		run.result = std::move(result);
		unjudged.push_back({item.candidate, item.task, item.run});
	}

	void EvolveEmber::Skip(size_t task, const std::string& reason)
	{
		report.tasks[task].skipped = reason;
		std::erase_if(waiting, [&](const Item& item)
		{
			return item.task == task;
		});
		std::erase_if(unjudged, [&](const Item& item)
		{
			return item.task == task;
		});
	}

	void EvolveEmber::Retry(Item item, std::deque<Item>& queue, const std::string& reason)
	{
		if (++item.attempts < attemptLimit)
		{
			item.ready = Clock::now() + retryDelay * item.attempts;
			queue.push_front(item);
			return;
		}
		// Missing results would make the comparison unfair, so the run ends here.
		Stop();
		message = "Stopped after repeated failures. " + reason;
	}

	void EvolveEmber::Judge(Item item)
	{
		Ember::Request request = JudgeRequest(report.tasks[item.task].task, RunOf(item).result, allowed, setup.approvals);
		request.omitEffort = item.attempts > 0; // The first failure may come from an unsupported effort level.
		judging.push_back({item, ai.Generate(std::move(request), judge)});
	}

	Usage EvolveEmber::JobUsage(const Job& job) const
	{
		return MeasureRequest(job->GetResult(), job->Charged());
	}

	void EvolveEmber::CollectJudgements()
	{
		std::vector<Judging> done;
		std::erase_if(judging, [&](Judging& entry)
		{
			if (!entry.job->Done())
				return false;
			done.push_back(std::move(entry));
			return true;
		});
		for (Ember::EvolveEmber::Judging& entry : done)
		{
			const Ember::Usage usage = JobUsage(entry.job);
			spent.Add(usage);
			measured.Add(usage);
			if (stopping || !report.tasks[entry.item.task].skipped.empty())
				continue;
			const Ember::Result& reply = entry.job->GetResult();
			if (!reply.error.empty())
			{
				Retry(entry.item, unjudged, "The scoring model failed. " + reply.error);
				continue;
			}
			Ember::PracticeRun& run = RunOf(entry.item);
			try
			{
				run.evaluation = ReadJudgement(reply);
			}
			catch (const std::exception& e)
			{
				if (++entry.item.attempts < attemptLimit)
				{
					unjudged.push_front(entry.item);
					continue;
				}
				run.evaluation.resultReason = std::string("Not scored. ") + e.what() + " This run does not count until you enter a score.";
			}
			SaveLog(entry.item, run.result);
			if (!entry.item.candidate)
			{
				SaveComparisons(entry.item);
			}
			++finishedRuns;
		}
	}

	void EvolveEmber::Advance()
	{
		if (phase == Phase::Practicing)
			AdvancePractice();
		else if (phase == Phase::FinalTest)
		{
			if (!limited)
			{
				report.candidates.front().tested = true;
				report.candidates[practicing].tested = true;
			}
			Evaluate();
		}
	}

	void EvolveEmber::AdvancePractice()
	{
		if (!limited)
			report.candidates[practicing].practiced = true;
		if (!report.candidates.front().practiced)
		{
			Finish("The limit was reached before the current harness finished its practice. Raise it or choose fewer requests.");
			return;
		}
		if (!report.Usable(false))
		{
			Finish("None of the practice requests fit the project any more.");
			return;
		}
		NextSuggestion();
	}

	void EvolveEmber::NextSuggestion()
	{
		const int runs = int(report.Usable(false)) * options.repeats + ReservedRuns();
		if (!limited && suggestionsUsed < options.suggestions && Affordable(runs))
		{
			phase = Phase::Suggesting;
			suggestionAttempts = 0;
			suggestionReady = {};
			rejection.clear();
			return;
		}
		if (suggestionsUsed < options.suggestions)
			shortened = true;
		if (const size_t best = report.Best())
		{
			BeginFinalTest(best);
		}
		else
		{
			Evaluate();
		}
	}

	void EvolveEmber::Suggest()
	{
		improving = report.Best();
		Ember::Request request = SuggestionRequest(report, improving, TraceBytes(judge), rejection);
		request.omitEffort = suggestionAttempts > 0;
		suggestion = ai.Generate(std::move(request), judge);
	}

	void EvolveEmber::CollectSuggestion()
	{
		if (!suggestion || !suggestion->Done())
			return;
		const std::shared_ptr<Ember::Operation> job = std::exchange(suggestion, {});
		spent.Add(JobUsage(job));
		if (stopping)
			return;
		const Ember::Result& reply = job->GetResult();
		try
		{
			if (!reply.error.empty())
				throw std::runtime_error(reply.error);
			report.candidates.push_back(ReadSuggestion(reply, report, improving));
			++suggestionsUsed;
			practicing = report.candidates.size() - 1;
			phase = Phase::Practicing;
			finishedRuns = 0;
			Queue(practicing, false);
		}
		catch (const std::exception& e)
		{
			const bool failed = !reply.error.empty();
			if (!failed)
				rejection = e.what();
			if (++suggestionAttempts < attemptLimit)
			{
				if (failed)
					suggestionReady = Clock::now() + retryDelay * suggestionAttempts;
			}
			else if (failed)
			{
				Stop();
				message = "Stopped because the suggesting model failed. " + reply.error;
			}
			else
			{
				ReportFailure(
					"Suggesting a harness change", "The model gave no usable suggestion. " + rejection, nullptr, {}, LOG_TYPE::ATTENTION);
				++suggestionsUsed;
				NextSuggestion();
			}
		}
	}

	void EvolveEmber::BeginFinalTest(size_t candidate)
	{
		phase = Phase::FinalTest;
		practicing = candidate;
		limited = false; // These runs were reserved.
		finishedRuns = 0;
		for (const size_t index : {size_t(0), candidate})
		{
			if (!report.candidates[index].tested)
				Queue(index, true);
		}
	}

	std::string EvolveEmber::Conclusion() const
	{
		std::string text;
		if (shortened)
			text = "The limit was reached. ";
		const size_t best = report.Best();
		if (!best)
			return text + "No suggestion beat the current harness. Nothing to apply.";
		const std::string blocker = report.Blocker(best);
		if (!blocker.empty())
			return text + "The best suggestion cannot be applied. " + blocker;
		return text + "Found a better harness. Review it before applying.";
	}

	std::string EvolveEmber::RunName(const Item& item) const
	{
		return std::format("{} run {}", item.candidate ? std::format("Suggestion {}", item.candidate) : std::string("Current"), item.run + 1);
	}

	std::string EvolveEmber::RunFolder(const Item& item) const
	{
		return session + "/" + requestFolders[item.task];
	}

	// Score edits and retests may refresh documents long after the user has opened them.
	void EvolveEmber::WriteReport(const std::string& path, const std::string& text)
	{
		const std::filesystem::path file = setup.project / Native(path);
		const std::map<std::string, uint64_t>::iterator previous = savedReports.find(path);
		const std::hash<std::string> fingerprint;
		if (fs::exists(file) && (previous == savedReports.end() || fingerprint(GameFiles::Read(file)) != previous->second))
		{
			throw std::runtime_error("The report was edited outside Evolve Ember. Your changes were kept.");
		}
		fs::create_directories(file.parent_path());
		GameFiles::Replace(file, text);
		savedReports[path] = fingerprint(text);
	}

	// Practice editors work in copies made before the first run, so none of them can read it.
	void EvolveEmber::SaveLog(const Item& item, const TrialResult& result)
	{
		Ember::PracticeRun& run = RunOf(item);
		// Next to the folder of the run, which must not exist before its files are published.
		const std::string path = std::format("{}/{}/{} log.md", PracticeFiles::folder, RunFolder(item), RunName(item));
		try
		{
			WriteReport(path,
				PracticeLog(report.tasks[item.task].task, RunName(item), result, run, Baseline(report, item.candidate, item.task, item.run)));
			run.log = path;
		}
		catch (const std::exception& e)
		{
			savedNotes += path + " could not be saved. " + e.what() + "\n";
		}
	}

	// Held-back pairs can finish in either order. Refresh the delta once the baseline arrives.
	void EvolveEmber::SaveComparisons(const Item& baseline)
	{
		for (size_t i = 1; i < report.candidates.size(); ++i)
		{
			std::map<uint64_t, std::vector<Ember::PracticeRun>>& runs = report.candidates[i].runs;
			const std::map<uint64_t, std::vector<Ember::PracticeRun>>::iterator found = runs.find(baseline.task);
			if (found == runs.end() || baseline.run >= found->second.size())
			{
				continue;
			}
			const Ember::PracticeRun& run = found->second[baseline.run];
			if (run.result.status == TrialResult::Finished)
			{
				SaveLog({i, baseline.task, baseline.run}, run.result);
			}
		}
	}

	void EvolveEmber::KeepFiles(const Item& item, const TrialResult& result)
	{
		const std::string name = RunFolder(item) + "/" + RunName(item);
		if (!result.filesError.empty())
			savedNotes += name + " could not be saved. " + result.filesError + "\n";
		if (result.files.empty())
			return;
		std::string digits = session;
		std::erase_if(digits, [](unsigned char c)
		{
			return !std::isdigit(c);
		});
		const std::string scope = std::format("Practice{}.Request{}.{}{}.Run{}", digits, item.task + 1,
			item.candidate ? "Suggestion" : "Current", item.candidate ? std::to_string(item.candidate) : "", item.run + 1);
		unsaved.push_back({result.files, name, scope});
	}

	void EvolveEmber::Regenerate()
	{
		if (phase != Phase::Finished || !ai.IsEnabled() || !measuredRuns)
		{
			return;
		}
		if (ProfilesChanged())
		{
			message = "A practice model or connection changed. Start a new practice.";
			return;
		}
		Evaluate();
	}

	void EvolveEmber::Evaluate()
	{
		review.clear();
		message.clear();
		if (limited || !measuredRuns || reserve < 4096 || !Affordable(0))
		{
			review = "**Incomplete** - Insufficient results or remaining budget for the final AI review.";
			Finish(Conclusion());
			return;
		}
		Ember::Profile profile = judge;
		if (!UsesPlan(profile.provider) && (!profile.maxTokens || profile.maxTokens > 2048))
		{
			profile.maxTokens = 2048;
		}
		Ember::Request request = FinalRequest(report, std::min<size_t>(TraceBytes(profile), (reserve - 2700) * 2));
		phase = Phase::Evaluating;
		finalJob = ai.Generate(std::move(request), profile);
	}

	void EvolveEmber::CollectFinal()
	{
		if (!finalJob->Done())
		{
			return;
		}
		const std::shared_ptr<Ember::Operation> job = std::exchange(finalJob, {});
		spent.Add(JobUsage(job));
		if (stopping)
		{
			Finish(message.empty() ? "Stopped." : message);
			return;
		}
		try
		{
			const Ember::Result& reply = job->GetResult();
			if (!reply.error.empty())
			{
				throw std::runtime_error(reply.error);
			}
			review = ReadFinal(reply);
		}
		catch (const std::exception& e)
		{
			review = "**Incomplete** - Final AI evaluation failed. " + std::string(SensitiveText(e.what()) ? "Details withheld." : e.what());
		}
		Finish(Conclusion());
	}

	void EvolveEmber::SaveFinal()
	{
		const std::string path = std::format("{}/{}/Final Evaluation.md", PracticeFiles::folder, session);
		finalPatch = SessionPatch(report, message, review);
		try
		{
			WriteReport(path, finalPatch);
			finalPath = path;
		}
		catch (const std::exception& e)
		{
			finalPath.clear();
			savedNotes += path + " could not be saved. " + e.what() + "\n";
		}
	}

	void EvolveEmber::Finish(const std::string& text)
	{
		if (stopping || review.empty())
		{
			review = "**Incomplete** - Local summary only. No final AI evaluation.";
		}
		stopping = false;
		message = text;
		SaveFinal();
		phase = unsaved.empty() ? Phase::Finished : Phase::Saving;
	}

	// One run at a time, because its scripts must compile together with those of the runs before it.
	void EvolveEmber::SaveFiles()
	{
		if (saving.Ready())
			PublishFiles();
		if (saving.Valid() || unsaved.empty())
			return;
		saving = BackgroundJobManager::Instance().Start("Saving Ember practice",
			[stager = stager, project = setup.project, run = unsaved.front()](std::stop_token)
		{
			return stager(project, run);
		}, BackgroundJobPolicy::Finish);
	}

	// The project history checks the disk right after the update of Evolve Ember. Files that appear later in
	// the frame would become the user's last action, which Undo removes.
	void EvolveEmber::PublishFiles()
	{
		const std::string name = unsaved.front().name;
		unsaved.pop_front();
		try
		{
			const Ember::PracticeFiles::Staged run = saving.Get();
			PracticeFiles::Publish(run);
			savedNotes += run.notes;
			savedFolder = std::format("{}/{}", PracticeFiles::folder, session);
		}
		catch (const std::exception& e)
		{
			savedNotes += name + " could not be saved. " + e.what() + "\n";
		}
	}

	void EvolveEmber::SetScore(size_t candidate, size_t task, size_t run, std::optional<double> score, Metric metric)
	{
		Ember::PracticeRun& target = report.candidates.at(candidate).runs.at(task).at(run);
		if (phase != Phase::Finished || target.result.status != TrialResult::Finished)
		{
			return;
		}
		if (score)
		{
			target.overrides[metric] = std::clamp(*score, 0., 100.);
		}
		else
		{
			target.overrides.erase(metric);
		}
		const Item item{candidate, task, run};
		SaveLog(item, target.result);
		if (!candidate)
		{
			SaveComparisons(item);
		}
		if (report.candidates.front().practiced)
		{
			message = Conclusion();
		}
		if (!review.starts_with("**Outdated"))
		{
			review = "**Outdated after a manual score change.** Regenerate to update the AI verdict.\n\n" + review;
		}
		SaveFinal();
	}

	std::string EvolveEmber::Apply(size_t candidate)
	{
		if (Running())
			return "Wait for the practice to finish.";
		if (std::string blocker = report.Blocker(candidate); !blocker.empty())
			return blocker;
		return ai.SetHarness(tuned, &report.candidates[candidate].harness);
	}
}

namespace Ember
{
	EvolveEmber::Phase EvolveEmber::GetPhase() const
	{
		return phase;
	}

	bool EvolveEmber::Running() const
	{
		return phase != Phase::Idle && phase != Phase::Finished;
	}

	bool EvolveEmber::Stopping() const
	{
		return stopping;
	}

	const std::string& EvolveEmber::SavedFolder() const
	{
		return savedFolder;
	}

	const std::string& EvolveEmber::SavedNotes() const
	{
		return savedNotes;
	}

	const std::string& EvolveEmber::Message() const
	{
		return message;
	}

	const Usage& EvolveEmber::Spent() const
	{
		return spent;
	}

	const Profile& EvolveEmber::Tuned() const
	{
		return tuned;
	}

	const Profile& EvolveEmber::Coach() const
	{
		return judge;
	}

	const PracticeReport& EvolveEmber::Report() const
	{
		return report;
	}
}
