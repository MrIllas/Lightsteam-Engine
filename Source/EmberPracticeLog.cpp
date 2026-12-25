#include "EmberPracticeLog.h"
#include "EmberChat.h"
#include <algorithm>
#include <set>
#include "EmberVault.h"
#include <format>

namespace Ember
{
	namespace
	{
		constexpr size_t partBytes = 2000; // The editor lays out the whole preview in every frame.

		std::string Clean(const std::string& text)
		{
			return SensitiveText(text) ? "[withheld because it may contain a secret]" : text;
		}

		std::string Shorten(const std::string& text)
		{
			if (text.size() <= partBytes) return text;
			size_t end = partBytes;
			while (end && (text[end] & 0xC0) == 0x80)
			{
				--end;
			}
			return text.substr(0, end) + "\n[shortened]";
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
				case TrialResult::Finished: return "Finished";
				case TrialResult::Unusable: return "Skipped, because the request no longer fits the project";
				case TrialResult::Stopped: return "Stopped";
				case TrialResult::ProviderFailed: return "The AI provider failed";
				default: return "The practice editor failed";
			}
		}

		constexpr Metric metrics[] = {Metric::AI, Metric::Engine, Metric::Result};

		const char* Label(Metric metric)
		{
			if (metric == Metric::AI) return "AI performance";
			if (metric == Metric::Engine) return "Engine capabilities";
			return "Result quality";
		}

		std::string Points(std::optional<double> value)
		{
			return value ? std::format("{:.1f}", *value) : "N/A";
		}

		std::string Delta(std::optional<double> value, std::optional<double> before)
		{
			if (!value || !before) return "-";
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
			for (const auto& item : run.evaluation.findings)
			{
				auto& group = issues[Key(item)];
				if (group.runs.empty() || item.severity == "Critical" || group.example.severity == "Minor") group.example = item;
				group.runs.insert(reference);
			}
		}

		std::string DescribeIssues(const Issues& issues)
		{
			std::string text, fixes;
			for (const auto* owner : {"AI", "Engine", "Shared", "Undetermined", "Restriction"})
			{
				std::string entries;
				for (const auto& [key, group] : issues)
				{
					const auto& item = group.example;
					if (item.owner != owner) continue;
					std::string examples;
					size_t shown = 0;
					for (const auto& reference : group.runs)
					{
						if (reference.empty() || ++shown > 3) break;
						if (!examples.empty()) examples += ", ";
						examples += reference;
					}
					const auto title = std::format("**[{}] {}**", item.severity, item.feature);
					entries += std::format("- {} - {}. Evidence: {}", title, item.issue, item.evidence);
					if (!examples.empty()) entries += std::format(" ({} runs, e.g. {})", group.runs.size(), examples);
					entries += "\n";
					fixes += std::format("- [ ] **{}** - {} - {} Expected impact: {}\n", owner, title, item.fix, item.impact);
				}
				if (!entries.empty()) text += Section(std::string_view(owner) == "Restriction" ? "Practice restrictions" : std::string(owner) + " issues", entries);
			}
			return text + Section("Recommended changes", fixes);
		}

		std::string DescribeProblems(const TrialResult& result)
		{
			std::string text;
			for (const auto& failure : result.failures)
			{
				text += "- " + Clean(failure) + "\n";
			}
			return text;
		}

		std::string DescribeSteps(const Json& steps)
		{
			std::string text;
			int number = 0;
			for (const auto& step : steps)
			{
				const char* state = step.at("skipped").get<bool>() ? " (skipped)" : step.at("failed").get<bool>() ? " (failed)" : "";
				text += std::format("### {}. {}{}\n\n", ++number, step.at("action").get<std::string>(), state);
				const auto& args = step.at("args");
				if (!args.empty()) text += Block(Shorten(Clean(args.dump(2, ' ', false, Json::error_handler_t::replace))), "json");
				const auto result = step.at("result").get<std::string>();
				if (!result.empty()) text += "\nResult\n" + Block(Shorten(Clean(result)));
				text += "\n";
			}
			return text;
		}
	}

	const PracticeRun* Baseline(const PracticeReport& report, size_t candidate, size_t task, size_t index)
	{
		if (!candidate) return nullptr;
		const auto& current = report.candidates.front().runs;
		const auto it = current.find(task);
		if (it == current.end() || index >= it->second.size()) return nullptr;
		const auto& run = it->second[index];
		return run.result.status == TrialResult::Finished ? &run : nullptr;
	}

	std::string RunPatch(const PracticeRun& run, const PracticeRun* baseline)
	{
		const auto& evaluation = run.evaluation;
		std::string text = "## Performance\n\n| Category | Score / 100 | Change |\n| --- | --- | --- |\n";
		for (const auto metric : metrics)
		{
			const auto score = run.Score(metric);
			text += std::format("| {}{} | {} | {} |\n", Label(metric), run.overrides.contains(metric) ? " (manual)" : "",
				Points(score), Delta(score, baseline ? baseline->Score(metric) : std::nullopt));
		}
		if (baseline) text += "\nChanges compare the same request and try with Current.\n";
		if (run.checkScore) text += "\n**Automatic checks** " + Points(run.checkScore) + " / 100. " + Clean(run.checkReason) + "\n";
		if (evaluation.resultScore)
		{
			text += "\n**Evaluator quality** " + Points(evaluation.resultScore) + " / 100.";
			if (!run.result.failures.empty()) text += " Recorded failures cap calculated quality at 40.";
			text += "\n";
		}
		if (!evaluation.resultReason.empty()) text += Section("Changes and result", "- " + evaluation.resultReason);
		text += Section("AI performance", evaluation.aiReason);
		text += Section("Engine capabilities", evaluation.engineReason);
		Issues issues;
		Gather(issues, run, "");
		if (baseline && baseline->Score() && run.Score())
		{
			Issues previous;
			Gather(previous, *baseline, "");
			std::string resolved, persistent, introduced;
			for (const auto& [key, issue] : previous)
			{
				auto& list = issues.contains(key) ? persistent : resolved;
				list += "- " + issue.example.issue + "\n";
			}
			for (const auto& [key, issue] : issues)
			{
				if (!previous.contains(key)) introduced += "- " + issue.example.issue + "\n";
			}
			text += Section("Newly reported", introduced) + Section("Persistent issues", persistent) + Section("No longer reported", resolved);
		}
		text += DescribeIssues(issues);
		if (evaluation.resultReason.empty()) text += "\n**Unscored** - No evaluation available.\n";
		return text;
	}

	std::string SessionPatch(const PracticeReport& report, const std::string& conclusion, const std::string& review)
	{
		std::string text = "# Final Evaluation\n\n**Evolve Ember decision** " + Clean(conclusion) + "\n";
		if (review.starts_with("**Incomplete") || review.starts_with("**Outdated"))
		{
			text += "\n" + review.substr(0, review.find('\n')) + "\n";
		}
		if (report.LowConfidence()) text += "\n**Low confidence** - Few requests or too few of your own.\n";
		if (!report.HoldsBack()) text += "\nNo held-back requests were available.\n";
		Issues issues;
		size_t completed = 0, scored = 0, pending = 0;
		for (const bool held : {false, true})
		{
			if (held && std::ranges::none_of(report.candidates.front().runs, [&](const auto& pair) { return report.tasks[pair.first].heldBack; }))
			{
				if (report.HoldsBack()) text += "\nHeld-back tests did not run.\n";
				continue;
			}
			text += held ? "\n## Held-back tests\n" : "\n## Practice\n";
			text += "\n| Configuration | Category | Score / 100 | Change | Requests |\n| --- | --- | --- | --- | --- |\n";
			for (size_t i = 0; i < report.candidates.size(); ++i)
			{
				const auto& candidate = report.candidates[i];
				if (held && !candidate.tested && std::ranges::none_of(candidate.runs, [&](const auto& pair) { return report.tasks[pair.first].heldBack; })) continue;
				for (const auto metric : metrics)
				{
					const auto comparison = report.Compare(0, i, held, metric);
					const std::optional<double> value = comparison.requests ? std::optional(comparison.after) : std::nullopt;
					text += std::format("| {} | {} | {} | {} | {} |\n", Name(i), Label(metric), Points(value),
						i ? Delta(value, comparison.before) : "-", comparison.requests);
				}
				for (const auto& [task, runs] : candidate.runs)
				{
					if (report.tasks[task].heldBack != held || !report.tasks[task].skipped.empty()) continue;
					for (size_t index = 0; index < runs.size(); ++index)
					{
						const auto& run = runs[index];
						if (run.result.status != TrialResult::Finished)
						{
							++pending;
							continue;
						}
						++completed;
						if (run.Score()) ++scored;
						Gather(issues, run, std::format("{} / request {} ({}) / try {}", Name(i), task + 1, Clean(report.tasks[task].task.title), index + 1));
					}
				}
			}
		}
		text += std::format("\n{} of {} completed runs scored. {} unfinished. Changes compare matching requests with Current.\n",
			scored, completed, pending);
		if (pending || scored < completed) text += "\n**Incomplete coverage** - Missing results are excluded from averages.\n";
		text += DescribeIssues(issues);
		if (!review.starts_with("**Incomplete")) text += Section("Final verdict", review);
		return text;
	}

	std::string PracticeLog(const TrialTask& task, const std::string& name, const TrialResult& result, const PracticeRun& run, const PracticeRun* baseline)
	{
		auto text = "# " + name + " - Patch notes\n\n" + RunPatch(run, baseline) + std::format("\n## Technical log\n\n- Status: {}\n- Time: {}\n- Tokens: {}\n- Model requests: {}\n", StatusLabel(result.status),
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
