#define IMGUI_DEFINE_MATH_OPERATORS
#include "EmberContextPanel.h"
#include "EditorTheme.h"
#include "ModuleAI.h"
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <array>
#include <format>

using namespace Ember;

namespace
{
	constexpr const char* popupName = "##context";
	constexpr uint64_t thresholds[] = {16000, 32000, 64000, 100000, 200000, 400000};
	constexpr size_t kinds = size_t(ContextKind::Count);

	// Ordered so that neighbors stay distinct with color vision deficiencies.
	constexpr std::array<ImU32, kinds> darkColors =
		{
			IM_COL32(0x33, 0x8C, 0xED, 255), IM_COL32(0xE7, 0x66, 0x24, 255),
			IM_COL32(0x00, 0xA8, 0x88, 255), IM_COL32(0xD2, 0x8E, 0x05, 255),
			IM_COL32(0xE2, 0x4D, 0x8B, 255), IM_COL32(0x0A, 0xAC, 0x23, 255),
			IM_COL32(0x98, 0x87, 0xEF, 255), IM_COL32(0xEB, 0x62, 0x63, 255)};
	constexpr std::array<ImU32, kinds> lightColors =
		{
			IM_COL32(0x25, 0x7D, 0xE0, 255), IM_COL32(0xF4, 0x72, 0x30, 255),
			IM_COL32(0x00, 0xB8, 0x94, 255), IM_COL32(0xF2, 0xA6, 0x00, 255),
			IM_COL32(0xEE, 0x7F, 0xAC, 255), IM_COL32(0x00, 0x8A, 0x17, 255),
			IM_COL32(0x6A, 0x4C, 0xE2, 255), IM_COL32(0xEC, 0x46, 0x47, 255)};

	struct Segment
	{
		std::string label;
		uint64_t tokens;
		ImU32 color;
	};

	ImU32 FreeColor()
	{
		return ImGui::GetColorU32(ImGuiCol_TextDisabled, .2f);
	}

	ImU32 KindColor(ContextKind kind)
	{
		const ImVec4& background = ImGui::GetStyleColorVec4(ImGuiCol_PopupBg);
		const bool light = background.x + background.y + background.z > 1.5f;
		return (light ? lightColors : darkColors)[size_t(kind)];
	}

	std::string Percent(uint64_t tokens, uint64_t window)
	{
		return std::format("{:.1f}%", 100. * tokens / window);
	}

	std::optional<uint64_t> UsedTokens(const Conversation& chat)
	{
		return chat.context ? chat.context->Total() : chat.lastContext;
	}

	// Empty when nothing could be priced. A plus sign marks an incomplete total.
	std::string CostText(const std::optional<double>& cost, bool unpriced)
	{
		return cost ? FormatCost(*cost) + (unpriced ? "+" : "") : "";
	}

	std::string Age(std::time_t measured)
	{
		const auto minutes = std::max<long long>(0, std::time(nullptr) - measured) / 60;
		if (minutes < 1)
		{
			return "just now";
		}
		if (minutes < 60)
		{
			return std::format("{}m ago", minutes);
		}
		if (minutes < 24 * 60)
		{
			return std::format("{}h ago", minutes / 60);
		}
		return std::format("{}d ago", minutes / (24 * 60));
	}

	void TextRight(const std::string& text, float right, ImGuiCol color = ImGuiCol_Text)
	{
		ImGui::SameLine(right - ImGui::CalcTextSize(text.c_str()).x);
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(color));
		ImGui::TextUnformatted(text.c_str());
		ImGui::PopStyleColor();
	}

	void TextEllipsis(const std::string& text, float width)
	{
		const ImVec2 position = ImGui::GetCursorScreenPos();
		const float needed = ImGui::CalcTextSize(text.c_str()).x;
		width = ImMax(1.f, ImMin(width, needed));
		ImGui::Dummy({width, ImGui::GetFontSize()});
		ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), position, position + ImVec2(width, ImGui::GetFontSize()),
			position.x + width, text.data(), text.data() + text.size(), nullptr);
		if (width < needed)
		{
			ImGui::SetItemTooltip("%s", text.c_str());
		}
	}

	// A zero color leaves the marker out. A zero window leaves the percentage out.
	void DrawRow(const std::string& label, uint64_t tokens, uint64_t window, ImU32 color)
	{
		const float font = ImGui::GetFontSize();
		const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
		const float count = window ? right - 4 * font : right;
		if (color)
		{
			const ImVec2 position = ImGui::GetCursorScreenPos() + ImVec2(0, font * .2f);
			ImGui::GetWindowDrawList()->AddRectFilled(position, position + ImVec2(font, font) * .6f, color, font * .1f);
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + font * 1.1f);
		}
		const std::string size = ShortTokenCount(tokens);
		TextEllipsis(label, count - ImGui::CalcTextSize(size.c_str()).x - ImGui::GetCursorPosX() - font * .5f);
		TextRight(size, count, ImGuiCol_TextDisabled);
		if (window)
		{
			TextRight(Percent(tokens, window), right);
		}
	}

	void DrawBar(const std::vector<Segment>& segments, uint64_t capacity)
	{
		const float height = ImGui::GetFontSize() * .4f;
		const float width = ImMax(1.f, ImGui::GetContentRegionAvail().x);
		const float gap = ImMax(1.f, ImTrunc(ImGui::GetFontSize() * .1f));
		const ImVec2 start = ImGui::GetCursorScreenPos();
		const ImVec2 end = start + ImVec2(width, height);
		ImDrawList* draw = ImGui::GetWindowDrawList();
		ImGui::Dummy({width, height});
		if (!capacity)
		{
			draw->AddRectFilled(start, end, FreeColor(), height * .25f);
			return;
		}

		float x = start.x;
		for (const Segment& segment : segments)
		{
			const float next = ImMin(end.x, x + float(double(width) * segment.tokens / capacity));
			if (segment.tokens && x < end.x)
			{
				const ImVec2 corner(ImMin(end.x, ImMax(x + 1, next - gap)), end.y);
				draw->AddRectFilled({x, start.y}, corner, segment.color, height * .25f);
				if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect({x, start.y - height}, {next, end.y + height}))
				{
					ImGui::SetTooltip("%s  %s", segment.label.c_str(), ShortTokenCount(segment.tokens).c_str());
				}
			}
			x = next;
		}
	}

	void DrawItems(const ContextUsage& usage, ContextKind kind)
	{
		const auto count = std::ranges::count(usage.items, kind, &ContextItem::kind);
		if (!count)
		{
			return;
		}
		const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
		const float label = ImGui::GetCursorPosX() + ImGui::GetTreeNodeToLabelSpacing();
		const std::string total = std::to_string(count);
		const bool open = ImGui::TreeNodeEx(ContextLabel(kind), ImGuiTreeNodeFlags_SpanAvailWidth, "%s", "");
		ImGui::SameLine(label);
		TextEllipsis(ContextLabel(kind), right - label - ImGui::CalcTextSize(total.c_str()).x - ImGui::GetFontSize() * .5f);
		TextRight(total, right, ImGuiCol_TextDisabled);
		if (!open)
		{
			return;
		}
		for (const ContextItem& item : usage.items)
		{
			if (item.kind == kind)
			{
				DrawRow(item.name, item.tokens, 0, 0);
			}
		}
		ImGui::TreePop();
	}

	void DrawBreakdown(const ContextUsage& usage, uint64_t window, uint64_t reserve, uint64_t free, ImU32 reserveColor)
	{
		for (size_t i = 0; i < kinds; ++i)
		{
			const ContextKind kind = ContextKind(i);
			if (const uint64_t tokens = usage.Total(kind))
			{
				DrawRow(ContextLabel(kind), tokens, window, KindColor(kind));
			}
		}
		if (window)
		{
			ImGui::Spacing();
			DrawRow("Compaction reserve", reserve, window, reserveColor);
			DrawRow("Free space", free, window, FreeColor());
		}
		ImGui::Separator();
		for (const ContextKind kind : {ContextKind::Skills, ContextKind::Tools, ContextKind::References, ContextKind::Attachments})
		{
			DrawItems(usage, kind);
		}
	}

	void DrawNote(const std::string& text)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
		ImGui::TextWrapped("%s", text.c_str());
		ImGui::PopStyleColor();
	}

	void DrawValue(const std::string& label, const std::string& value)
	{
		const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
		TextEllipsis(label, right - ImGui::GetCursorPosX() - ImGui::CalcTextSize(value.c_str()).x - ImGui::GetFontSize() * .5f);
		TextRight(value, right);
	}

	void DrawTurnCosts(const Conversation& chat)
	{
		if (!ImGui::TreeNodeEx("Cost per turn", ImGuiTreeNodeFlags_SpanAvailWidth))
		{
			return;
		}
		for (size_t i = 0; i < chat.turns.size(); ++i)
		{
			const Turn& turn = chat.turns[i];
			if (turn.cost || turn.unpriced)
			{
				DrawValue(std::format("#{}  {}", i + 1, turn.modelName),
					turn.cost ? CostText(turn.cost, turn.unpriced) : "Unpriced");
			}
		}
		ImGui::TreePop();
	}

	void DrawCost(const Conversation& chat)
	{
		const ChatCost cost = chat.Cost();
		if (!cost.total && !cost.unpriced)
		{
			return;
		}
		uint64_t input = 0;
		uint64_t cached = 0;
		for (const Turn& turn : chat.turns)
		{
			input += turn.usage.input.value_or(0);
			cached += turn.usage.input ? turn.usage.cached.value_or(0) : 0;
		}

		ImGui::Separator();
		ImGui::TextUnformatted("Cost");
		ImGui::Spacing();
		DrawValue("Total cost", cost.total ? CostText(cost.total, cost.unpriced) : "Unpriced");
		if (cached)
		{
			DrawValue("Cache hit rate", Percent(cached, input));
		}
		if (cost.unpriced)
		{
			DrawValue("Unpriced turns", std::to_string(cost.unpriced));
		}
		DrawTurnCosts(chat);
		DrawNote("Estimated in USD from pi.dev prices when each request finished. Your provider's bill may differ.");
	}
}

void EmberContextPanel::Draw(ModuleAI& ai, const Conversation& chat, ImVec2 position, float width)
{
	const float font = ImGui::GetFontSize();
	if (width < font)
	{
		return;
	}
	const Profile* active = ai.Active();
	ImGui::PushFont(nullptr, font * .88f);
	const bool pressed = DrawUsage(chat, active ? active->ContextWindow() : 0, position, width);
	ImGui::PopFont();
	if (pressed)
	{
		error.clear();
		ImGui::OpenPopup(popupName);
	}
	if (!ImGui::IsPopupOpen(popupName))
	{
		return;
	}

	const ImGuiViewport* viewport = ImGui::GetWindowViewport();
	const float popupWidth = ImMin(font * 23, viewport->WorkSize.x - font);
	const float left = ImClamp(position.x, viewport->WorkPos.x + font * .5f,
		viewport->WorkPos.x + viewport->WorkSize.x - popupWidth - font * .5f);
	const float bottom = position.y - font * .7f;
	const float available = ImMax(font * 4, bottom - viewport->WorkPos.y - font * .5f);
	ImGui::SetNextWindowPos({left, bottom}, ImGuiCond_Always, {0, 1});
	ImGui::SetNextWindowSizeConstraints({popupWidth, 0}, {popupWidth, available});
	ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, font * .65f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ImTrunc(font * .75f), ImTrunc(font * .65f)));
	if (ImGui::BeginPopup(popupName, ImGuiWindowFlags_NoMove))
	{
		DrawPopup(ai, chat);
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar(2);
}

bool EmberContextPanel::DrawUsage(const Conversation& chat, uint64_t window, ImVec2 position, float width) const
{
	const float font = ImGui::GetFontSize();
	const std::optional<uint64_t> used = UsedTokens(chat);
	const ChatCost spent = chat.Cost();
	const std::string cost = CostText(spent.total, spent.unpriced);
	const float costWidth = ImGui::CalcTextSize(cost.c_str()).x;
	float meter = window ? font * 1.8f : 0;
	if (!cost.empty() && costWidth <= width && costWidth > width - meter - font * .45f)
	{
		meter = 0; // The cost matters more than the bar when only one fits.
	}
	const float room = width - (meter ? meter + font * .45f : 0);
	const auto fits = [room](const std::string& text) { return ImGui::CalcTextSize(text.c_str()).x <= room; };

	const std::string time = FormatDuration(chat.elapsedMs / 1000);
	const std::string count = chat.tokens ? TokenCount(*chat.tokens) + (chat.partialUsage ? "+ tokens" : " tokens") : "";
	const std::string percent = window && used ? Percent(*used, window) : "";
	const std::string totals = cost.empty() || count.empty() ? cost + count : cost + " | " + count;
	std::string text = "Context";
	if (chat.elapsedMs || chat.tokens || used)
	{
		text = totals.empty() ? time : totals + " | " + time;
		if (!percent.empty() && fits(text + " | " + percent + " context"))
		{
			text += " | " + percent + " context";
		}
		else if (!percent.empty() && fits(text + " | " + percent))
		{
			text += " | " + percent;
		}
		if (!totals.empty() && !fits(text))
		{
			text = totals;
		}
		if (!cost.empty() && !fits(text))
		{
			text = cost;
		}
	}
	if (!fits(text))
	{
		text = "Usage";
	}
	if (meter && !fits(text))
	{
		text.clear();
	}

	const float textWidth = ImMin(room, ImGui::CalcTextSize(text.c_str()).x);
	const float total = ImMax(1.f, text.empty() ? ImMin(meter, width) : width - room + textWidth);
	ImGui::SetCursorScreenPos(position);
	const bool pressed = ImGui::InvisibleButton("##usage", {total, font}, ImGuiButtonFlags_EnableNav);
	const bool highlighted = ImGui::IsItemHovered() || ImGui::IsPopupOpen(popupName);
	const ImU32 ink = ImGui::GetColorU32(highlighted ? ImGuiCol_Text : ImGuiCol_TextDisabled);
	ImDrawList* draw = ImGui::GetWindowDrawList();
	if (meter)
	{
		const ImVec2 start = position + ImVec2(0, font * .25f);
		const ImVec2 end = start + ImVec2(ImMin(meter, width), font * .5f);
		const float share = used ? ImSaturate(float(double(*used) / window)) : 0;
		draw->AddRectFilled(start, end, ImGui::GetColorU32(ImGuiCol_TextDisabled, .35f), font * .25f);
		if (share > 0)
		{
			draw->PushClipRect(start, {start.x + ImMax(2.f, (end.x - start.x) * share), end.y}, true);
			draw->AddRectFilled(start, end, ImGui::GetColorU32(ImGuiCol_TextLink), font * .25f);
			draw->PopClipRect();
		}
	}
	if (!text.empty())
	{
		const ImVec2 start = position + ImVec2(width - room, 0);
		ImGui::PushStyleColor(ImGuiCol_Text, ink);
		ImGui::RenderTextEllipsis(draw, start, start + ImVec2(textWidth, font), start.x + textWidth,
			text.data(), text.data() + text.size(), nullptr);
		ImGui::PopStyleColor();
	}

	if (!ImGui::IsPopupOpen(popupName) && ImGui::BeginItemTooltip())
	{
		ImGui::TextUnformatted("Conversation");
		ImGui::Separator();
		if (!cost.empty())
		{
			ImGui::Text("Estimated cost  %s", cost.c_str());
		}
		ImGui::Text("Generation time  %s", time.c_str());
		if (chat.tokens)
		{
			ImGui::Text("Reported tokens  %s", TokenCount(*chat.tokens).c_str());
		}
		if (!percent.empty())
		{
			ImGui::Text("Last context  %s / %s (%s)", TokenCount(*used).c_str(), TokenCount(window).c_str(), percent.c_str());
		}
		if (chat.partialUsage)
		{
			ImGui::TextDisabled("Some requests did not report complete usage.");
		}
		ImGui::TextDisabled("Click for the context breakdown.");
		ImGui::EndTooltip();
	}
	return pressed;
}

void EmberContextPanel::DrawPopup(ModuleAI& ai, const Conversation& chat)
{
	const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
	const Profile* active = ai.Active();
	const uint64_t window = active ? active->ContextWindow() : 0;
	const uint64_t used = UsedTokens(chat).value_or(0);
	const bool estimated = chat.context && !chat.context->exact;
	const std::string prefix = estimated ? "~" : "";

	ImGui::TextUnformatted("Context");
	ImGui::Spacing();
	if (window)
	{
		ImGui::Text("%s%.0f%% used", prefix.c_str(), 100. * used / window);
		TextRight(prefix + ShortTokenCount(used) + " / " + ShortTokenCount(window), right, ImGuiCol_TextDisabled);
	}
	else
	{
		ImGui::Text("%s%s tokens used", prefix.c_str(), ShortTokenCount(used).c_str());
	}

	const uint64_t remaining = window > used ? window - used : 0;
	const uint64_t reserve = window ? std::min(remaining, window - CompactionThreshold(*active)) : 0;
	const ImU32 reserveColor = ImGui::GetColorU32(ImGuiCol_TextDisabled, .6f);
	std::vector<Segment> segments;
	if (chat.context)
	{
		for (size_t i = 0; i < kinds; ++i)
		{
			const ContextKind kind = ContextKind(i);
			segments.push_back({ContextLabel(kind), chat.context->Total(kind), KindColor(kind)});
		}
	}
	else
	{
		segments.push_back({"Used", used, ImGui::GetColorU32(ImGuiCol_TextLink)});
	}
	// The reserve sits at the end, so it starts where compaction does.
	segments.push_back({"Free space", remaining - reserve, FreeColor()});
	segments.push_back({"Compaction reserve", reserve, reserveColor});
	DrawBar(segments, std::max(window, used));
	ImGui::Spacing();

	if (chat.context)
	{
		// Changing the threshold replaces the saved profiles, so active is stale after this call.
		DrawThreshold(ai);
		ImGui::Spacing();
		DrawBreakdown(*chat.context, window, reserve, remaining - reserve, reserveColor);
		ImGui::Separator();
		std::string note = "Category sizes are estimates. ";
		if (estimated)
		{
			note += "The provider did not report usage, so the total is an estimate too. ";
		}
		DrawNote(note + "Updated " + Age(chat.context->measured) + ". Refreshes after each model request.");
	}
	else
	{
		DrawThreshold(ai);
		ImGui::Separator();
		DrawNote(chat.lastContext ? "Send a message to see the breakdown." : "Send a message to see context usage.");
	}
	DrawCost(chat);
}

void EmberContextPanel::DrawThreshold(ModuleAI& ai)
{
	const Profile* active = ai.Active();
	if (!active)
	{
		return;
	}
	const uint64_t automatic = AutomaticThreshold(*active);
	const uint64_t threshold = CompactionThreshold(*active);
	const bool known = active->ContextWindow() != 0;
	const std::string automaticLabel = "Auto (" + ShortTokenCount(automatic) + ")";
	const std::string preview = threshold < automatic ? ShortTokenCount(threshold) : automaticLabel;

	const float font = ImGui::GetFontSize();
	const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
	const float width = ImMin(font * 9, ImGui::GetContentRegionAvail().x * .5f);
	std::optional<uint64_t> selected;
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Auto-compact at");
	ImGui::SameLine(right - width);
	ImGui::SetNextItemWidth(width);
	ImGui::BeginDisabled(!known);
	if (ImGui::BeginCombo("##threshold", preview.c_str()))
	{
		if (ImGui::Selectable(automaticLabel.c_str(), threshold == automatic))
		{
			selected = 0;
		}
		for (const uint64_t size : thresholds)
		{
			if (size < automatic && ImGui::Selectable(ShortTokenCount(size).c_str(), threshold == size))
			{
				selected = size;
			}
		}
		ImGui::EndCombo();
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip("Only older messages can be shortened. Skills, tools and\n"
						  "attachments can still push a request past this size.");

	if (known)
	{
		DrawNote("Lower uses less of your limit. Ember shortens older messages sooner.");
	}
	else
	{
		DrawNote("This model's window size is unknown. Auto-compact assumes " + TokenCount(FallbackWindow) + " tokens.");
		if (configure && ImGui::TextLink("Set the context window"))
		{
			configure();
			ImGui::CloseCurrentPopup();
		}
	}

	if (selected)
	{
		Profile choice = *active;
		if (*selected)
		{
			choice.compactAt[choice.model] = *selected;
		}
		else
		{
			choice.compactAt.erase(choice.model);
		}
		error = ai.Save(choice, {}, false);
	}
	if (!error.empty())
	{
		ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Error);
		ImGui::TextWrapped("%s", error.c_str());
		ImGui::PopStyleColor();
	}
}
