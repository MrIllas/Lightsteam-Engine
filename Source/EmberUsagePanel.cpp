#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberUsagePanel.h"
#include "EditorTheme.h"
#include "EmberChat.h"
#include "ModuleAI.h"
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <format>

using namespace Ember;

namespace
{
	constexpr size_t namedModels = EditorTheme::SeriesColors - 1; // The rest share the "Other" color.
	constexpr int maxBars = 60;
	constexpr float segmentGap = 2;

	struct Row
	{
		UsageKey key;
		Usage usage;
	};

	// One bar of the chart. It covers several days when the range is long.
	struct Bar
	{
		Day first;
		Day last;
		uint64_t total = 0;
		std::vector<uint64_t> models; // Same order as the rows.
	};

	// Most used first. The order covers the whole project, so changing the chart's range keeps every color.
	std::vector<Row> RankModels(const std::map<Day, ModelUsage>& days)
	{
		ModelUsage totals;
		for (const auto& [day, models] : days)
		{
			for (const auto& [key, usage] : models)
			{
				totals[key].Add(usage);
			}
		}
		std::vector<Row> rows;
		for (const auto& [key, usage] : totals)
		{
			rows.push_back({key, usage});
		}
		std::ranges::stable_sort(rows, std::ranges::greater{}, [](const Row& row) { return row.usage.total; });
		return rows;
	}

	std::vector<Bar> GroupDays(const std::map<Day, ModelUsage>& days, const std::vector<Row>& rows, int range)
	{
		const Day last = std::max(Today(), days.rbegin()->first);
		Day first = last - std::chrono::days(range - 1);
		if (!range)
		{
			first = std::min(days.begin()->first, last - std::chrono::days(6));
		}
		const int count = int((last - first).count()) + 1;
		const int perBar = (count + maxBars - 1) / maxBars;

		std::vector<Bar> bars;
		for (Day day = first; day <= last; day += std::chrono::days(perBar))
		{
			const Day end = std::min(last, day + std::chrono::days(perBar - 1));
			bars.push_back({day, end, 0, std::vector<uint64_t>(rows.size())});
		}
		for (auto it = days.lower_bound(first); it != days.end(); ++it)
		{
			Bar& bar = bars[(it->first - first).count() / perBar];
			for (size_t i = 0; i < rows.size(); ++i)
			{
				const auto usage = it->second.find(rows[i].key);
				if (usage != it->second.end())
				{
					bar.models[i] += usage->second.total;
					bar.total += usage->second.total;
				}
			}
		}
		return bars;
	}

	ImU32 ModelColor(size_t index)
	{
		if (index < namedModels)
		{
			return EditorTheme::SeriesColor(index, ImGuiCol_WindowBg);
		}
		return ImGui::GetColorU32(ImGuiCol_TextDisabled, .6f);
	}

	std::string ModelLabel(const UsageKey& key)
	{
		return std::format("{} ({})", key.model, key.provider);
	}

	std::string CostLabel(const Usage& usage)
	{
		if (usage.cost)
		{
			return FormatCost(*usage.cost) + (usage.unpriced ? "+" : "");
		}
		return usage.unpriced ? "Unpriced" : "Local";
	}

	std::string DateLabel(const Bar& bar)
	{
		if (bar.first == bar.last)
		{
			return std::format("{:%d %b %Y}", bar.first);
		}
		return std::format("{:%d %b %Y} - {:%d %b %Y}", bar.first, bar.last);
	}

	std::string ShortCount(double value)
	{
		if (value >= 1e9)
		{
			return std::format("{:g}B", value / 1e9);
		}
		if (value >= 1e6)
		{
			return std::format("{:g}M", value / 1e6);
		}
		if (value >= 1e4)
		{
			return std::format("{:g}K", value / 1e3);
		}
		return std::format("{:g}", value);
	}

	// The smallest of 1, 2 or 5 times a power of ten that covers the peak in four steps.
	double AxisStep(uint64_t peak)
	{
		const double least = std::max(1., peak / 4.);
		const double power = std::pow(10., std::floor(std::log10(least)));
		for (const double factor : {1., 2., 5.})
		{
			if (factor * power >= least)
			{
				return factor * power;
			}
		}
		return 10 * power;
	}

	void DrawSwatch(ImU32 color)
	{
		const float size = ImTrunc(ImGui::GetFontSize() * .65f);
		const ImVec2 position = ImGui::GetCursorScreenPos() + ImVec2(0, ImTrunc((ImGui::GetTextLineHeight() - size) * .5f));
		ImGui::GetWindowDrawList()->AddRectFilled(position, position + ImVec2(size, size), color, 2);
		ImGui::Dummy({size, ImGui::GetTextLineHeight()});
		ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
	}

	void DrawSummary(const std::vector<Row>& rows)
	{
		Usage total;
		for (const Row& row : rows)
		{
			total.Add(row.usage);
		}
		ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.7f);
		ImGui::Text("%s%s", TokenCount(total.total).c_str(), total.unreported ? "+" : "");
		ImGui::PopFont();
		ImGui::TextDisabled("Total tokens in this project");

		std::string details = TokenCount(total.requests) + (total.requests == 1 ? " request" : " requests");
		if (total.cost || total.unpriced)
		{
			details += " | Estimated cost: " + CostLabel(total);
		}
		ImGui::TextWrapped("%s", details.c_str());
		if (total.unreported)
		{
			ImGui::TextWrapped("%s %s not report complete usage, so the real total may be higher.",
				TokenCount(total.unreported).c_str(), total.unreported == 1 ? "request did" : "requests did");
		}
	}

	void DrawTooltip(const Bar& bar, const std::vector<Row>& rows)
	{
		if (!ImGui::BeginTooltip())
		{
			return;
		}
		ImGui::TextUnformatted(DateLabel(bar).c_str());
		ImGui::Text("%s tokens", TokenCount(bar.total).c_str());
		if (bar.total)
		{
			ImGui::Separator();
		}
		for (size_t i = 0; i < rows.size(); ++i)
		{
			if (bar.models[i])
			{
				DrawSwatch(ModelColor(i));
				ImGui::Text("%s  %s", TokenCount(bar.models[i]).c_str(), ModelLabel(rows[i].key).c_str());
			}
		}
		ImGui::EndTooltip();
	}

	// Stacks the models from the baseline up. The "Other" models form one segment.
	void DrawBar(ImDrawList* draw, const Bar& bar, float left, float width, float bottom, float scale)
	{
		std::vector<std::pair<uint64_t, ImU32>> segments;
		uint64_t other = 0;
		for (size_t i = 0; i < bar.models.size(); ++i)
		{
			if (i >= namedModels)
			{
				other += bar.models[i];
			}
			else if (bar.models[i])
			{
				segments.push_back({bar.models[i], ModelColor(i)});
			}
		}
		if (other)
		{
			segments.push_back({other, ModelColor(namedModels)});
		}

		uint64_t below = 0;
		for (size_t i = 0; i < segments.size(); ++i)
		{
			const bool last = i + 1 == segments.size();
			const float lower = bottom - below * scale;
			below += segments[i].first;
			float upper = bottom - below * scale;
			if (last)
			{
				upper = ImMin(upper, bottom - 1); // Any usage stays visible.
			}
			else if (lower - upper > segmentGap * 2)
			{
				upper += segmentGap;
			}
			draw->AddRectFilled({left, upper}, {left + width, lower}, segments[i].second,
				last ? ImMin(4.f, (lower - upper) * .5f) : 0, ImDrawFlags_RoundCornersTop);
		}
	}

	void DrawDates(ImDrawList* draw, const std::vector<Bar>& bars, ImVec2 origin, float slot, float right)
	{
		const bool years = bars.back().last - bars.front().first > std::chrono::days(300);
		auto label = [&](const Bar& bar)
		{
			return years ? std::format("{:%b %Y}", bar.first) : std::format("{:%d %b}", bar.first);
		};
		const float widest = ImGui::CalcTextSize(years ? "MMM 0000" : "00 MMM").x + ImGui::GetFontSize();
		const size_t step = std::max<size_t>(1, size_t(std::ceil(widest / slot)));
		float free = origin.x; // Where the next label can start.
		for (size_t i = 0; i < bars.size(); i += step)
		{
			const std::string text = label(bars[i]);
			const float width = ImGui::CalcTextSize(text.c_str()).x;
			const float left = ImMax(origin.x, origin.x + (i + .5f) * slot - width * .5f);
			if (left >= free && left + width <= right)
			{
				free = left + width + ImGui::GetFontSize() * .5f;
				draw->AddText({left, origin.y}, ImGui::GetColorU32(ImGuiCol_TextDisabled), text.c_str());
			}
		}
	}

	void DrawChart(const std::vector<Bar>& bars, const std::vector<Row>& rows)
	{
		const uint64_t peak = std::ranges::max(bars, {}, &Bar::total).total;
		if (!peak)
		{
			ImGui::TextDisabled("No usage in this period.");
			return;
		}
		const float font = ImGui::GetFontSize();
		const ImVec2 start = ImGui::GetCursorScreenPos();
		const ImVec2 size = {ImMax(font * 8, ImGui::GetContentRegionAvail().x), font * 14};
		ImGui::InvisibleButton("##chart", size);
		const bool hovered = ImGui::IsItemHovered();
		if (!ImGui::IsItemVisible())
		{
			return;
		}

		const double step = AxisStep(peak);
		const int steps = int(std::ceil(peak / step));
		float labels = 0;
		for (int i = 0; i <= steps; ++i)
		{
			labels = ImMax(labels, ImGui::CalcTextSize(ShortCount(i * step).c_str()).x);
		}
		const float left = start.x + labels + font * .5f;
		const float right = start.x + size.x;
		const float top = start.y + font * .5f;
		const float bottom = start.y + size.y - font * 1.5f;

		ImDrawList* draw = ImGui::GetWindowDrawList();
		for (int i = 0; i <= steps; ++i)
		{
			const std::string text = ShortCount(i * step);
			const float y = ImTrunc(bottom - (bottom - top) * i / steps);
			draw->AddLine({left, y}, {right, y}, ImGui::GetColorU32(ImGuiCol_Border, i ? .6f : 1));
			draw->AddText({left - font * .5f - ImGui::CalcTextSize(text.c_str()).x, y - font * .5f},
				ImGui::GetColorU32(ImGuiCol_TextDisabled), text.c_str());
		}

		const float slot = (right - left) / bars.size();
		const float width = ImClamp(ImTrunc(slot * .7f), 1.f, 24.f);
		const float scale = float((bottom - top) / (step * steps));
		const float mouse = ImGui::GetIO().MousePos.x;
		for (size_t i = 0; i < bars.size(); ++i)
		{
			const float slotLeft = left + i * slot;
			if (hovered && mouse >= slotLeft && mouse < slotLeft + slot)
			{
				draw->AddRectFilled({slotLeft, top}, {slotLeft + slot, bottom}, ImGui::GetColorU32(ImGuiCol_Text, .08f));
				DrawTooltip(bars[i], rows);
			}
			DrawBar(draw, bars[i], ImTrunc(slotLeft + (slot - width) * .5f), width, bottom, scale);
		}
		DrawDates(draw, bars, {left, bottom + font * .4f}, slot, right);
	}

	void DrawLegend(const std::vector<Row>& rows)
	{
		if (rows.size() < 2)
		{
			return;
		}
		const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
		const float swatch = ImGui::GetFontSize() * .65f + ImGui::GetStyle().ItemInnerSpacing.x;
		for (size_t i = 0; i < ImMin(rows.size(), namedModels + 1); ++i)
		{
			const std::string label = i < namedModels ? ModelLabel(rows[i].key) : "Other";
			const float spacing = ImGui::GetFontSize();
			if (i && ImGui::GetItemRectMax().x + spacing + swatch + ImGui::CalcTextSize(label.c_str()).x <= right)
			{
				ImGui::SameLine(0, spacing);
			}
			DrawSwatch(ModelColor(i));
			ImGui::TextUnformatted(label.c_str());
		}
	}

	void DrawNumber(const std::string& text)
	{
		ImGui::TableNextColumn();
		const float space = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(text.c_str()).x;
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImMax(0.f, space));
		ImGui::TextUnformatted(text.c_str());
	}

	void DrawModels(const std::vector<Row>& rows)
	{
		constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerH;
		const float height = ImGui::GetTextLineHeight() + ImGui::GetStyle().CellPadding.y * 2;
		const ImVec2 size = {0, height * (rows.size() + 1) + ImGui::GetStyle().ScrollbarSize + 2};
		if (!ImGui::BeginTable("##models", 8, flags, size))
		{
			return;
		}
		for (const char* column : {"Model", "Provider", "Total", "Input", "Cached", "Output", "Reasoning", "Cost"})
		{
			ImGui::TableSetupColumn(column);
		}
		ImGui::TableHeadersRow();
		for (size_t i = 0; i < rows.size(); ++i)
		{
			const auto& [key, usage] = rows[i];
			ImGui::TableNextColumn();
			DrawSwatch(ModelColor(i));
			ImGui::TextUnformatted(key.model.c_str());
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(key.provider.c_str());
			DrawNumber(TokenCount(usage.total) + (usage.unreported ? "+" : ""));
			DrawNumber(TokenCount(usage.input));
			DrawNumber(TokenCount(usage.cached));
			DrawNumber(TokenCount(usage.output));
			DrawNumber(TokenCount(usage.reasoning));
			DrawNumber(CostLabel(usage));
		}
		ImGui::EndTable();
	}
}

void EmberUsagePanel::DrawRange()
{
	ImGui::RadioButton("7 days", &range, 7);
	ImGui::SameLine();
	ImGui::RadioButton("30 days", &range, 30);
	ImGui::SameLine();
	ImGui::RadioButton("Total", &range, 0);
}

void EmberUsagePanel::Draw(const ModuleAI& ai)
{
	if (!ai.UsageError().empty())
	{
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Error);
		ImGui::TextWrapped("%s", ai.UsageError().c_str());
		ImGui::PopStyleColor();
	}
	const auto& days = ai.GetUsage().Days();
	if (days.empty())
	{
		ImGui::TextWrapped("No usage recorded in this project yet. Ember counts tokens from each request you send.");
		return;
	}

	const std::vector<Row> rows = RankModels(days);
	DrawSummary(rows);
	ImGui::Spacing();
	ImGui::SeparatorText("Tokens over time");
	DrawRange();
	DrawChart(GroupDays(days, rows, range), rows);
	DrawLegend(rows);
	ImGui::Spacing();
	ImGui::SeparatorText("Models");
	DrawModels(rows);
	ImGui::TextWrapped("Input includes cached tokens and output includes reasoning. Costs are estimates in USD, so your provider's bill may differ.");
}
