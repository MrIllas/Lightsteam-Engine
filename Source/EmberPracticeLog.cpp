#include "EmberPracticeLog.h"
#include "EmberChat.h"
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

		std::string Section(const char* title, const std::string& text)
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

		std::string DescribeScore(const char* name, const std::optional<double>& score, const std::string& reason)
		{
			if (!score && reason.empty()) return {};
			return std::format("### {}: {}\n\n{}\n\n", name, score ? std::format("{:.0f}", *score) : "no score", Clean(reason));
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

	std::string PracticeLog(const TrialTask& task, const std::string& name, const TrialResult& result, const PracticeRun& run)
	{
		auto text = std::format("# {}\n\n- Status: {}\n- Time: {}\n- Tokens: {}\n- Model requests: {}\n", name, StatusLabel(result.status),
			FormatDuration(result.elapsedMs / 1000), TokenCount(result.Total().total), result.requests);
		text += Section("Request", Clean(task.request));
		text += Section("Error", Clean(result.error));
		text += Section("Scores", DescribeScore("Automatic checks", run.checkScore, run.checkReason) + DescribeScore("AI evaluator", run.aiScore, run.aiReason));
		text += Section("Problems during the run", DescribeProblems(result));
		text += Section("Scene changes", Clean(result.sceneChanges));
		text += Section("File changes", Clean(result.fileChanges));
		text += Section("What Ember did", DescribeSteps(result.steps));
		// Last, so an unfinished code block in it cannot hide anything else.
		text += Section("Answer", Clean(result.answer));
		return text;
	}
}
