#include "EmberPractice.h"
#include "EmberVault.h"
#include <algorithm>
#include <format>
#include <numeric>
#include <set>

namespace Ember
{
	namespace
	{
		constexpr double scoreMargin = 5, tokenSaving = .8, failedLimit = 40;
		constexpr size_t confidentRequests = 12, confidentOwnRequests = 3;

		size_t PrefixLength(const std::string& text, size_t limit)
		{
			size_t end = std::min(limit, text.size());
			while (end > 0 && end < text.size() && (text[end] & 0xC0) == 0x80)
			{
				--end;
			}
			return end;
		}

		std::string FolderName(const std::string& title)
		{
			constexpr size_t limit = 32; // Windows limits the length of the whole path.
			std::string name;
			for (const char c : title.substr(0, title.find_first_of("\r\n")))
			{
				const bool invalid = static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"/\\|?*").contains(c);
				name += invalid ? ' ' : c;
			}
			name.resize(PrefixLength(name, limit));
			const size_t first = name.find_first_not_of(" ."), last = name.find_last_not_of(" .");
			if (first == name.npos)
				return "Request";
			name = name.substr(first, last - first + 1);
			return ValidFileName(name) ? name : "Request " + name;
		}
	}

	std::string PracticeExcerpt(const std::string& text, size_t limit)
	{
		constexpr std::string_view withheld = "[withheld]";
		constexpr std::string_view suffix = " [shortened]";
		if (SensitiveText(text))
		{
			return limit >= withheld.size() ? std::string(withheld) : std::string();
		}
		if (text.size() <= limit)
		{
			return text;
		}
		if (limit < suffix.size())
		{
			return text.substr(0, PrefixLength(text, limit));
		}
		return text.substr(0, PrefixLength(text, limit - suffix.size())) + std::string(suffix);
	}

	std::vector<std::string> RequestFolders(const std::vector<PracticeTask>& tasks)
	{
		std::vector<std::string> folders;
		std::set<std::string> used;
		for (const Ember::PracticeTask& item : tasks)
		{
			const std::string name = FolderName(item.task.title);
			std::string unique = name;
			for (int number = 2; !used.insert(LowerCase(unique)).second; ++number)
			{
				unique = std::format("{} {}", name, number);
			}
			folders.push_back(unique);
		}
		return folders;
	}

	std::optional<double> PracticeRun::Score(Metric metric) const
	{
		const std::map<Ember::Metric, double>::const_iterator edited = overrides.find(metric);
		if (edited != overrides.end())
		{
			return edited->second;
		}
		if (metric == Metric::AI)
		{
			return evaluation.aiScore;
		}
		if (metric == Metric::Engine)
		{
			return evaluation.engineScore;
		}
		if (!evaluation.resultScore)
		{
			return {};
		}
		double quality = *evaluation.resultScore;
		if (checkScore)
		{
			quality = (quality + *checkScore) / 2;
		}
		return LimitScore(quality, result);
	}

	bool HarnessComparison::Better() const
	{
		if (!requests)
			return false;
		if (after >= before + scoreMargin)
			return true;
		return after >= before && tokensBefore > 0 && tokensAfter <= tokensBefore * tokenSaving;
	}

	size_t HeldBackCount(size_t requests)
	{
		return requests < 2 ? 0 : std::max<size_t>(1, requests / 3);
	}

	bool PracticeReport::HoldsBack() const
	{
		return std::ranges::any_of(tasks, &PracticeTask::heldBack);
	}

	void PracticeReport::HoldBack(std::mt19937& random)
	{
		std::vector<size_t> order(tasks.size());
		std::iota(order.begin(), order.end(), size_t{});
		std::ranges::shuffle(order, random);
		const size_t count = HeldBackCount(tasks.size());
		for (size_t i = 0; i < order.size(); ++i)
		{
			tasks[order[i]].heldBack = i < count;
		}
	}

	std::optional<double> PracticeReport::Average(size_t candidate, size_t task, Metric metric) const
	{
		const std::map<uint64_t, std::vector<Ember::PracticeRun>>::const_iterator runs = candidates[candidate].runs.find(task);
		if (runs == candidates[candidate].runs.end())
			return {};
		double total = 0;
		int count = 0;
		for (const Ember::PracticeRun& run : runs->second)
		{
			if (const std::optional<double> score = run.Score(metric))
			{
				total += *score;
				++count;
			}
		}
		return count ? std::optional(total / count) : std::nullopt;
	}

	HarnessComparison PracticeReport::Compare(size_t base, size_t candidate, bool heldBack, Metric metric) const
	{
		HarnessComparison result;
		auto tokens = [&](size_t index, size_t task)
		{
			const std::vector<Ember::PracticeRun>& runs = candidates[index].runs.at(task);
			double total = 0;
			for (const Ember::PracticeRun& run : runs)
			{
				total += double(run.result.Total().total);
			}
			return total / runs.size();
		};
		for (size_t i = 0; i < tasks.size(); ++i)
		{
			if (tasks[i].heldBack != heldBack || !tasks[i].skipped.empty())
				continue;
			const std::optional<double> before = Average(base, i, metric), after = Average(candidate, i, metric);
			if (!before || !after)
				continue;
			result.before += *before;
			result.after += *after;
			result.tokensBefore += tokens(base, i);
			result.tokensAfter += tokens(candidate, i);
			++result.requests;
		}
		if (!result.requests)
			return result;
		for (double* value : {&result.before, &result.after, &result.tokensBefore, &result.tokensAfter})
		{
			*value /= double(result.requests);
		}
		return result;
	}

	size_t PracticeReport::Best() const
	{
		size_t best = 0;
		for (size_t i = 1; i < candidates.size(); ++i)
		{
			if (!candidates[i].practiced || !Compare(0, i, false).Better())
				continue;
			if (!best || Compare(best, i, false).Better())
				best = i;
		}
		return best;
	}

	std::string PracticeReport::Blocker(size_t candidate) const
	{
		if (!candidate || candidate >= candidates.size())
			return "This is the harness in use.";
		if (!candidates[candidate].practiced)
			return "Its practice did not finish.";
		if (!Compare(0, candidate, false).Better())
			return "It does not beat the current harness in practice.";
		if (!HoldsBack())
			return {};
		if (!candidates[candidate].tested || !candidates.front().tested)
			return "It was not tested on the held-back requests.";
		const Ember::HarnessComparison final = Compare(0, candidate, true);
		if (!final.requests)
			return "No held-back request could be scored.";
		if (final.after < final.before)
			return "It is worse than the current harness on the held-back requests.";
		return {};
	}

	size_t PracticeReport::Usable(bool heldBack) const
	{
		return std::ranges::count_if(tasks, [&](const PracticeTask& item)
		{
			return item.heldBack == heldBack && item.skipped.empty();
		});
	}

	bool PracticeReport::LowConfidence() const
	{
		const std::ptrdiff_t own = std::ranges::count_if(tasks, [](const PracticeTask& item)
		{
			return item.skipped.empty() && item.task.source != TrialSource::Bundled;
		});
		return Usable(false) + Usable(true) < confidentRequests || size_t(own) < confidentOwnRequests;
	}

	std::optional<double> MeasuredScore(const TrialTask& task, const TrialResult& result, std::string& reason)
	{
		if (task.source != TrialSource::Bundled || result.checks.empty())
			return {};
		size_t passed = 0;
		for (const Ember::TrialChecks::Outcome& check : result.checks)
		{
			passed += check.passed;
			if (!check.passed)
				reason += check.name + " failed" + (check.detail.empty() ? "" : ": " + check.detail) + "\n";
		}
		reason = std::format("{} of {} automatic checks passed\n", passed, result.checks.size()) + reason;
		return 100. * passed / result.checks.size();
	}

	double LimitScore(double score, const TrialResult& result)
	{
		score = std::clamp(score, 0., 100.);
		return result.failures.empty() ? score : std::min(score, failedLimit);
	}
}
