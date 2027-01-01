#include "EmberPracticeLog.h"
#include "EmberChat.h"
#include "EmberVault.h"
#include <algorithm>
#include <format>
#include <set>

namespace Ember
{
	namespace
	{
		constexpr size_t partBytes = 2000; // The editor lays out the whole preview in every frame.

		std::string Clean(const std::string& text)
		{
			return SensitiveText(text) ? "[withheld because it may contain a secret]" : text;
		}

		// The preview ends a block at any line that starts with three backticks.
		std::string Block(std::string text, const char* language = "")
		{
			for (size_t at = text.find("```"); at != text.npos; at = text.find("```", at))
			{
				text.replace(at, 3, "'''");
			}
			return std::format("```{}\n{}\n```\n", language, text);
		}

		std::string Section(const std::string& title, const std::string& text)
		{
			return text.empty() ? "" : std::format("\n## {}\n\n{}\n", title, text);
		}

		std::string StatusLabel(TrialResult::Status status)
		{
			switch (status)
			{
				case TrialResult::Finished:
					return "Finished";
				case TrialResult::Unusable:
					return "Skipped, because the request no longer fits the project";
				case TrialResult::Stopped:
					return "Stopped";
				case TrialResult::ProviderFailed:
					return "The AI provider failed";
				default:
					return "The practice editor failed";
			}
		}

		constexpr Metric metrics[] = {Metric::AI, Metric::Engine, Metric::Result};

		const char* Label(Metric metric)
		{
			if (metric == Metric::AI)
			{
				return "AI performance";
			}
			if (metric == Metric::Engine)
			{
				return "Engine capabilities";
			}
			return "Result quality";
		}

		std::string Points(std::optional<double> value)
		{
			return value ? std::format("{:.1f}", *value) : "N/A";
		}

		std::string Delta(std::optional<double> value, std::optional<double> before)
		{
			if (!value || !before)
			{
				return "-";
			}
			return std::format("{:+.1f}", *value - *before);
		}

		std::string Name(size_t candidate)
		{
			return candidate ? std::format("Suggestion {}", candidate) : "Current";
		}

		struct Issue
		{
			Finding example;
			std::set<std::string> runs;
		};
		using Issues = std::map<std::string, Issue>;

		std::string Key(const Finding& item)
		{
			return LowerCase(item.owner + "/" + item.feature + "/" + item.issue);
		}

		void Gather(Issues& issues, const PracticeRun& run, const std::string& reference)
		{
			for (const Ember::Finding& item : run.evaluation.findings)
			{
				Ember::Issue& group = issues[Key(item)];
				if (group.runs.empty() || item.severity == "Critical" || group.example.severity == "Minor")
				{
					group.example = item;
				}
				group.runs.insert(reference);
			}
		}

		std::string DescribeIssues(const Issues& issues)
		{
			std::string text, fixes;
			for (const char* owner : {"AI", "Engine", "Shared", "Undetermined", "Restriction"})
			{
				std::string entries;
				for (const std::pair<const std::string, Ember::Issue>& keyEntry : issues)
				{
					const Ember::Issue& group = keyEntry.second;
					const Ember::Finding& item = group.example;
					if (item.owner != owner)
					{
						continue;
					}
					std::string examples;
					size_t shown = 0;
					for (const std::string& reference : group.runs)
					{
						if (reference.empty() || ++shown > 3)
						{
							break;
						}
						if (!examples.empty())
						{
							examples += ", ";
						}
						examples += reference;
					}
					const std::string title = std::format("**[{}] {}**", item.severity, item.feature);
					entries += std::format("- {} - {}. Evidence: {}", title, item.issue, item.evidence);
					if (!examples.empty())
					{
						entries += std::format(" ({} runs, e.g. {})", group.runs.size(), examples);
					}
					entries += "\n";
					fixes += std::format("- [ ] **{}** - {} - {} Expected impact: {}\n", owner, title, item.fix, item.impact);
				}
				if (!entries.empty())
				{
					text +=
						Section(std::string_view(owner) == "Restriction" ? "Practice restrictions" : std::string(owner) + " issues", entries);
				}
			}
			return text + Section("Recommended changes", fixes);
		}

		std::string ScoreTable(const PracticeReport& report, bool heldBack)
		{
			std::string rows;
			for (size_t i = 0; i < report.candidates.size(); ++i)
			{
				const Ember::HarnessCandidate& candidate = report.candidates[i];
				if (heldBack && !candidate.tested &&
					std::ranges::none_of(candidate.runs, [&](const std::pair<const uint64_t, std::vector<Ember::PracticeRun>>& entry)
				{
					return report.tasks[entry.first].heldBack;
				}))
				{
					continue;
				}
				for (const Ember::Metric metric : metrics)
				{
					const Ember::HarnessComparison comparison = report.Compare(0, i, heldBack, metric);
					std::optional<double> value;
					if (comparison.requests)
					{
						value = comparison.after;
					}
					rows += std::format("| {} | {} | {} | {} | {} |\n", Name(i), Label(metric), Points(value),
						i ? Delta(value, comparison.before) : "-", comparison.requests);
				}
			}
			if (heldBack && rows.empty())
			{
				return "\nHeld-back tests did not run.\n";
			}
			return Section(heldBack ? "Held-back tests" : "Practice",
				"| Configuration | Category | Score / 100 | Change | Requests |\n| --- | --- | --- | --- | --- |\n" + rows);
		}

		std::string DescribeProblems(const TrialResult& result)
		{
			std::string text;
			for (const std::string& failure : result.failures)
			{
				text += "- " + Clean(failure) + "\n";
			}
			return text;
		}

		std::string DescribeSteps(const Json& steps)
		{
			std::string text;
			int number = 0;
			for (const nlohmann::json& step : steps)
			{
				const char* state = step.at("skipped").get<bool>() ? " (skipped)" : step.at("failed").get<bool>() ? " (failed)" : "";
				std::string actor;
				if (step.contains("worker"))
					actor = Clean(step.at("worker").get<std::string>()) + " · ";
				text += std::format("### {}. {}{}{}\n\n", ++number, actor, step.at("action").get<std::string>(), state);
				const nlohmann::json& args = step.at("args");
				if (!args.empty())
				{
					text += Block(PracticeExcerpt(args.dump(2, ' ', false, Json::error_handler_t::replace), partBytes), "json");
				}
				const std::string result = step.at("result").get<std::string>();
				if (!result.empty())
				{
					text += "\nResult\n" + Block(PracticeExcerpt(result, partBytes));
				}
				text += "\n";
			}
			return text;
		}
	}

	const PracticeRun* Baseline(const PracticeReport& report, size_t candidate, size_t task, size_t index)
	{
		if (!candidate)
		{
			return nullptr;
		}
		const std::map<uint64_t, std::vector<Ember::PracticeRun>>& current = report.candidates.front().runs;
		const std::map<uint64_t, std::vector<Ember::PracticeRun>>::const_iterator it = current.find(task);
		if (it == current.end() || index >= it->second.size())
		{
			return nullptr;
		}
		const Ember::PracticeRun& run = it->second[index];
		return run.result.status == TrialResult::Finished ? &run : nullptr;
	}

	std::string RunPatch(const PracticeRun& run, const PracticeRun* baseline)
	{
		const Ember::Evaluation& evaluation = run.evaluation;
		std::string text = "## Performance\n\n| Category | Score / 100 | Change |\n| --- | --- | --- |\n";
		for (const Ember::Metric metric : metrics)
		{
			const std::optional<double> score = run.Score(metric);
			text += std::format("| {}{} | {} | {} |\n", Label(metric), run.overrides.contains(metric) ? " (manual)" : "", Points(score),
				Delta(score, baseline ? baseline->Score(metric) : std::nullopt));
		}
		if (baseline)
		{
			text += "\nChanges compare the same request and try with Current.\n";
		}
		if (run.checkScore)
		{
			text += "\n**Automatic checks** " + Points(run.checkScore) + " / 100. " + Clean(run.checkReason) + "\n";
		}
		if (evaluation.resultScore)
		{
			text += "\n**Evaluator quality** " + Points(evaluation.resultScore) + " / 100.";
			if (!run.result.failures.empty())
			{
				text += " Recorded failures cap calculated quality at 40.";
			}
			text += "\n";
		}
		if (!evaluation.resultReason.empty())
		{
			text += Section("Changes and result", "- " + evaluation.resultReason);
		}
		text += Section("AI performance", evaluation.aiReason);
		text += Section("Engine capabilities", evaluation.engineReason);
		Issues issues;
		Gather(issues, run, "");
		if (baseline && baseline->Score() && run.Score())
		{
			Issues previous;
			Gather(previous, *baseline, "");
			std::string resolved, persistent, introduced;
			for (const std::pair<const std::string, Ember::Issue>& keyEntry : previous)
			{
				const std::string& key = keyEntry.first;
				const Ember::Issue& issue = keyEntry.second;
				std::string& list = issues.contains(key) ? persistent : resolved;
				list += "- " + issue.example.issue + "\n";
			}
			for (const std::pair<const std::string, Ember::Issue>& keyEntry : issues)
			{
				const std::string& key = keyEntry.first;
				const Ember::Issue& issue = keyEntry.second;
				if (!previous.contains(key))
				{
					introduced += "- " + issue.example.issue + "\n";
				}
			}
			text += Section("Newly reported", introduced) + Section("Persistent issues", persistent) + Section("No longer reported", resolved);
		}
		text += DescribeIssues(issues);
		if (evaluation.resultReason.empty())
		{
			text += "\n**Unscored** - No evaluation available.\n";
		}
		return text;
	}

	std::string SessionPatch(const PracticeReport& report, const std::string& conclusion, const std::string& review)
	{
		std::string text = "# Final Evaluation\n\n**Evolve Ember decision** " + Clean(conclusion) + "\n";
		const bool incomplete = review.starts_with("**Incomplete");
		const bool outdated = review.starts_with("**Outdated");
		if (incomplete || outdated)
		{
			text += "\n" + review.substr(0, review.find('\n')) + "\n";
		}
		if (report.LowConfidence())
		{
			text += "\n**Low confidence** - Few requests or too few of your own.\n";
		}
		text += ScoreTable(report, false);
		if (report.HoldsBack())
		{
			text += ScoreTable(report, true);
		}
		else
		{
			text += "\nNo held-back requests were available.\n";
		}
		Issues issues;
		size_t completed = 0, scored = 0, pending = 0;
		for (size_t i = 0; i < report.candidates.size(); ++i)
		{
			const Ember::HarnessCandidate& candidate = report.candidates[i];
			for (const std::pair<const uint64_t, std::vector<Ember::PracticeRun>>& taskEntry : candidate.runs)
			{
				const uint64_t& task = taskEntry.first;
				const std::vector<Ember::PracticeRun>& runs = taskEntry.second;
				if (!report.tasks[task].skipped.empty())
				{
					continue;
				}
				for (size_t index = 0; index < runs.size(); ++index)
				{
					const Ember::PracticeRun& run = runs[index];
					if (run.result.status != TrialResult::Finished)
					{
						++pending;
						continue;
					}
					++completed;
					if (run.Score())
					{
						++scored;
					}
					Gather(issues, run,
						std::format("{} / request {} ({}) / try {}", Name(i), task + 1, Clean(report.tasks[task].task.title), index + 1));
				}
			}
		}
		text += std::format(
			"\n{} of {} completed runs scored. {} unfinished. Changes compare matching requests with Current.\n", scored, completed, pending);
		if (pending || scored < completed)
		{
			text += "\n**Incomplete coverage** - Missing results are excluded from averages.\n";
		}
		text += DescribeIssues(issues);
		if (outdated)
		{
			const size_t body = review.find("\n\n");
			if (body != review.npos)
			{
				text += Section("Previous verdict", review.substr(body + 2));
			}
		}
		else if (!incomplete)
		{
			text += Section("Final verdict", review);
		}
		return text;
	}

	std::string PracticeLog(
		const TrialTask& task, const std::string& name, const TrialResult& result, const PracticeRun& run, const PracticeRun* baseline)
	{
		std::string text = "# " + name + " - Patch notes\n\n" + RunPatch(run, baseline) +
			std::format("\n## Technical log\n\n- Status: {}\n- Time: {}\n- Tokens: {}\n- Model requests: {}\n", StatusLabel(result.status),
				FormatDuration(result.elapsedMs / 1000), TokenCount(result.Total().total), result.requests);
		text += Section("Request", Clean(task.request));
		text += Section("Error", Clean(result.error));
		text += Section("Problems during the run", DescribeProblems(result));
		text += Section("Scene changes", Clean(result.sceneChanges));
		text += Section("File changes", Clean(result.fileChanges));
		text += Section("What Ember did", DescribeSteps(result.steps));
		// Last, so an unfinished code block in it cannot hide anything else.
		text += Section("Answer", Clean(result.answer));
		return text;
	}
}
