#include "EmberContext.h"
#include <algorithm>
#include <format>

namespace Ember
{
	namespace
	{
		constexpr uint64_t attachmentTokens = 1024;

		uint64_t EstimateTokens(size_t bytes)
		{
			return bytes / 4;
		}

		uint64_t Remaining(uint64_t total, uint64_t used)
		{
			return total > used ? total - used : 0;
		}

		uint64_t Sum(const std::vector<ContextItem>& items)
		{
			uint64_t total = 0;
			for (const ContextItem& item : items)
			{
				total += item.tokens;
			}
			return total;
		}

		uint64_t EstimateReply(const Result& result)
		{
			size_t bytes = result.text.size();
			for (const ToolCall& call : result.calls)
			{
				bytes += call.name.size() + call.arguments.dump().size();
			}
			return EstimateTokens(bytes);
		}

		void FitItems(std::vector<ContextItem>& items, uint64_t target)
		{
			const uint64_t estimated = Sum(items);
			if (!estimated)
			{
				items.front().tokens = target;
				return;
			}

			// The size of a PDF or recording says little about its tokens.
			// Give it the surplus instead of inflating every text category.
			uint64_t unmeasured = std::ranges::count(items, true, &ContextItem::unmeasured);
			if (unmeasured && target > estimated)
			{
				uint64_t surplus = target - estimated;
				for (ContextItem& item : items)
				{
					if (!item.unmeasured)
					{
						continue;
					}
					const uint64_t share = surplus / unmeasured;
					item.tokens += share;
					surplus -= share;
					--unmeasured;
				}
				return;
			}

			uint64_t rounding = target;
			for (ContextItem& item : items)
			{
				item.tokens = item.tokens * target / estimated;
				rounding -= item.tokens;
			}
			items.front().tokens += rounding;
		}
	}

	uint64_t ContextUsage::Total() const
	{
		return Sum(items);
	}

	uint64_t ContextUsage::Total(ContextKind kind) const
	{
		uint64_t total = 0;
		for (const ContextItem& item : items)
		{
			if (item.kind == kind)
			{
				total += item.tokens;
			}
		}
		return total;
	}

	uint64_t AutomaticThreshold(const Profile& profile)
	{
		const uint64_t known = profile.ContextWindow();
		const uint64_t window = known ? known : FallbackWindow;
		const uint64_t reply = profile.maxTokens > 0 ? uint64_t(profile.maxTokens) : window / 5;
		return std::min(window * 4 / 5, Remaining(window, reply));
	}

	uint64_t CompactionThreshold(const Profile& profile)
	{
		const uint64_t automatic = AutomaticThreshold(profile);
		const std::map<std::string, uint64_t>::const_iterator saved = profile.compactAt.find(profile.model);
		return saved == profile.compactAt.end() ? automatic : std::min(automatic, saved->second);
	}

	void RecordContext(Request& request, ContextKind kind, const std::string& name, size_t bytes)
	{
		request.context.push_back({kind, name, EstimateTokens(bytes)});
	}

	void RecordAttachment(Request& request, const std::string& name, size_t textBytes, size_t firstAttachment)
	{
		ContextItem item{ContextKind::Attachments, name, EstimateTokens(textBytes)};
		for (size_t i = firstAttachment; i < request.attachments.size(); ++i)
		{
			item.tokens += attachmentTokens;
			item.unmeasured |= !request.attachments[i].mime.starts_with("image/");
		}
		request.context.push_back(std::move(item));
	}

	void MeasureContext(Request& request)
	{
		uint64_t instructions = 0;
		uint64_t input = 0;
		for (const ContextItem& item : request.context)
		{
			const bool guidance = item.kind == ContextKind::Skills || item.kind == ContextKind::Project;
			(guidance ? instructions : input) += item.tokens;
		}

		uint64_t messages = Remaining(EstimateTokens(request.input.size()) + request.attachments.size() * attachmentTokens, input);
		for (const Exchange& exchange : request.history)
		{
			messages += EstimateTokens(exchange.user.size() + exchange.assistant.size());
		}

		for (const Tool& tool : request.tools)
		{
			RecordContext(request, ContextKind::Tools, tool.name, tool.name.size() + tool.description.size() + tool.parameters.dump().size());
		}
		request.context.push_back({ContextKind::System, "", Remaining(EstimateTokens(request.instructions.size()), instructions)});
		// CompleteContext adds the reply and rounding to the first item.
		request.context.insert(request.context.begin(), {ContextKind::Messages, "", messages});
	}

	ContextUsage CompleteContext(std::vector<ContextItem> items, const Result& result)
	{
		if (items.empty())
		{
			items.push_back({});
		}
		uint64_t input = result.usage.input.value_or(Sum(items));
		uint64_t output = result.usage.output.value_or(EstimateReply(result));
		const std::optional<uint64_t> total = result.usage.Total();
		if (total && result.usage.input)
		{
			output = Remaining(*total, input);
		}
		else if (total)
		{
			output = std::min(output, *total);
			input = *total - output;
		}

		FitItems(items, input);
		items.front().tokens += output;
		return {std::move(items), total.has_value(), std::time(nullptr)};
	}

	const char* ContextLabel(ContextKind kind)
	{
		switch (kind)
		{
			case ContextKind::Messages:
				return "Messages";
			case ContextKind::Results:
				return "Editor results and task state";
			case ContextKind::Tools:
				return "Tools";
			case ContextKind::System:
				return "System prompt";
			case ContextKind::Skills:
				return "Skills";
			case ContextKind::Project:
				return "Project instructions";
			case ContextKind::References:
				return "References and documentation";
			case ContextKind::Attachments:
				return "Attachments and screenshots";
			default:
				return "Other";
		}
	}

	std::string ShortTokenCount(uint64_t value)
	{
		if (value < 1000)
		{
			return std::to_string(value);
		}
		// Switch units early so that 999,950 does not become 1000K.
		const bool millions = value >= 999950;
		std::string text = std::format("{:.1f}", value / (millions ? 1000000. : 1000.));
		if (text.ends_with(".0"))
		{
			text.resize(text.size() - 2);
		}
		return text + (millions ? "M" : "K");
	}
}
