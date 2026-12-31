#include "WindowConsole.h"
#include "WindowCodeEditor.h"

#include "Loggs.h"
#include "ModuleEditor.h"
#include "ImGuiUtilities.h"
#include "SceneToolbar.h"
#include "ImGui/misc/cpp/imgui_stdlib.h"
#include "External/PugiXml/src/pugixml.hpp"
#include <algorithm>
#include <format>
#include <vector>

namespace
{
	ImGuiWindow* VisibleView(const char* title)
	{
		ImGuiWindow* view = ImGui::FindWindowByName(title);
		return view && view->Active && !view->Hidden ? view : nullptr;
	}
}

WindowConsole::WindowConsole(bool enabled) : Window(enabled)
{
	name = "Console";

	loggs = Loggs::Instance();
}

WindowConsole::~WindowConsole()
{
	if (ownsLogs) loggs->Delete();
}

void WindowConsole::Update()
{
	const auto view = [&]()
	{
		return showTime | (collapse << 1) | (logError << 2) | (logAttention << 3) | (logEngine << 4) | (logSuccess << 5) | (showEmber << 6) | (showEngine << 7);
	};
	const int previousView = view();
	if (BeginWindow())
	{
		ClearGUI();
		ImGui::SameLine();
		LogGUI();
		ImGui::SameLine();
		SourceGUI("Ember", "Ember.Information", showEmber);
		ImGui::SameLine();
		SourceGUI("Engine", "Icon.Engine", showEngine);
		if (previousView != view()) anchor = caret = {};
		const bool searchChanged = SearchGUI();

		DrawPlayIssue();
		if (ImGui::BeginChild("TextArea", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar))
		{
			DrawLogText(searchChanged);
		}
		ImGui::EndChild();
	}
	ImGui::End();
}

bool WindowConsole::SearchGUI()
{
	const auto& style = ImGui::GetStyle();
	const float jumpWidth = ImGui::CalcTextSize("Jump to Latest").x + 2 * style.FramePadding.x;
	const float gap = style.ItemSpacing.x;
	const float minimum = ImGui::CalcTextSize("Search Console...").x + 2 * style.FramePadding.x;
	ImGui::SameLine();
	if (ImGui::GetContentRegionAvail().x < minimum + jumpWidth + gap) ImGui::NewLine();
	const float width = ImGui::GetContentRegionAvail().x;
	const bool inlineJump = width > jumpWidth + gap + ImGui::CalcTextSize("Search").x + 2 * style.FramePadding.x;
	if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_F)) ImGui::SetKeyboardFocusHere();
	ImGui::SetNextItemWidth(inlineJump ? width - jumpWidth - gap : -1.f);
	const bool changed = ImGui::InputTextWithHint("##Find", "Search Console...", &search, ImGuiInputTextFlags_EscapeClearsAll);
	ImGui::SetItemTooltip("Search messages (Ctrl+F). Escape clears the search.");
	if (inlineJump) ImGui::SameLine();
	ImGui::BeginDisabled(follow);
	if (ImGui::Button("Jump to Latest"))
	{
		follow = true;
		previousScroll = 0;
	}
	ImGui::EndDisabled();
	return changed;
}

void WindowConsole::CollectMessages(double now)
{
	std::erase_if(messages, [now](const Message& entry) { return entry.expires <= now; });
	for (; nextMessage < loggs->Size(); ++nextMessage)
	{
		const auto source = loggs->GetSource(nextMessage);
		const auto type = loggs->GetType(nextMessage);
		if (source == LOG_SOURCE::EMBER) continue;
		if (source == LOG_SOURCE::ENGINE && type != LOG_TYPE::ATTENTION && type != LOG_TYPE::ERRO) continue;
		if (type == LOG_TYPE::ERRO && !logError) continue;
		if (type == LOG_TYPE::ATTENTION && !logAttention) continue;
		if (type == LOG_TYPE::SUCCESS && !logSuccess) continue;
		if (type == LOG_TYPE::ENGINE && !logEngine) continue;

		const std::string_view text = loggs->GetString(nextMessage);
		if (text.empty()) continue;
		const auto repeated = std::ranges::find_if(messages, [&](const Message& entry)
		{
			return loggs->GetSource(entry.index) == source && loggs->GetType(entry.index) == type &&
				loggs->GetString(entry.index) == text;
		});
		unsigned count = 1;
		if (repeated != messages.end())
		{
			count += repeated->count;
			messages.erase(repeated);
		}
		if (messages.size() == 8) messages.erase(messages.begin());
		messages.push_back({nextMessage, count, now + (type == LOG_TYPE::ERRO ? 10.0 : 5.0)});
	}
}

void WindowConsole::DrawMessages(bool playing)
{
	const double now = ImGui::GetTime();
	CollectMessages(now);
	if (messages.empty()) return;

	// Keep messages over the rendered view and under menus and other panels.
	ImGuiWindow* scene = VisibleView("Scene");
	ImGuiWindow* game = VisibleView("Game");
	const bool overGame = game && (playing || !scene);
	ImGuiWindow* view = overGame ? game : scene;
	if (!view) return;
	const ImRect area = view->InnerRect;
	const float width = area.GetWidth() * .55f;
	if (width <= 0) return;
	const float tools = overGame ? ImGui::GetFrameHeightWithSpacing() : SceneToolbar::Height();
	ImVec2 origin(area.Min.x + ImGui::GetFontSize(), area.Min.y + tools + ImGui::GetFontSize());
	ImDrawList* draw = view->DrawList;
	draw->PushClipRect(area.Min, area.Max);
	const float size = ImGui::GetFontSize();
	for (const auto& entry : messages)
	{
		const auto type = loggs->GetType(entry.index);
		ImVec4 color(1, 1, 1, 1);
		if (type == LOG_TYPE::SUCCESS) color = EditorTheme::Success;
		else if (type == LOG_TYPE::ATTENTION) color = EditorTheme::Warning;
		else if (type == LOG_TYPE::ERRO) color = EditorTheme::Error;
		color.w = float((std::min)(1.0, (entry.expires - now) / .6));

		std::string line;
		if (entry.count > 1) line = std::format("[{}] ", entry.count);
		line += loggs->GetString(entry.index);
		std::ranges::replace(line, '\n', ' ');
		std::ranges::replace(line, '\r', ' ');
		const char* end = nullptr;
		ImGui::GetFont()->CalcTextSizeA(size, width, 0, line.data(), line.data() + line.size(), &end);
		if (end < line.data() + line.size())
		{
			line.resize(end - line.data());
			line += "...";
		}
		const auto shadow = ImGui::GetColorU32(ImVec4(0, 0, 0, .9f * color.w));
		draw->AddText({origin.x + 1, origin.y + 1}, shadow, line.c_str());
		draw->AddText(origin, ImGui::GetColorU32(color), line.c_str());
		origin.y += ImGui::GetTextLineHeightWithSpacing();
	}
	draw->PopClipRect();
}

bool WindowConsole::ReportPlay(Authoring::Result result)
{
	playIssue = {};
	if (result.ok) return ScriptUI::Report(result);

	if (result.data.value("code", "") == "LS422")
	{
		const auto status = Authoring::GetProject().Status();
		if (status.at("state") == "Failed")
		{
			for (const auto& issue : status.at("diagnostics"))
			{
				if (issue.value("severity", "") != "Error") continue;
				result.data = issue;
				break;
			}
		}
	}

	playIssue.path = result.data.value("path", "");
	playIssue.line = result.data.value("line", 0);
	playIssue.column = result.data.value("column", 0);
	playIssue.message = "Play blocked. ";
	if (playIssue.line > 0 && !playIssue.path.empty())
	{
		playIssue.message += std::format("{}({},{}) {} ", playIssue.path, playIssue.line, playIssue.column, result.data.value("code", ""));
	}
	else if (!playIssue.path.empty() && !result.Message().contains(playIssue.path))
	{
		playIssue.message += playIssue.path + "  ";
	}
	playIssue.message += result.Message();
	result.data["message"] = playIssue.message;
	return ScriptUI::Report(result);
}

void WindowConsole::DrawPlayIssue()
{
	if (playIssue.message.empty()) return;

	ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Error);
	ImGui::TextWrapped("%s", playIssue.message.c_str());
	ImGui::PopStyleColor();
	if (Authoring::GetProject().Buffers().contains(playIssue.path))
	{
		if (ImGui::SmallButton("Open Script"))
		{
			ScriptUI::Open(playIssue.path, playIssue.line, playIssue.column);
		}
		ImGui::SameLine();
	}
	if (ImGui::SmallButton("Dismiss")) playIssue = {};
	ImGui::Separator();
}

void WindowConsole::DrawLogText(bool searchChanged)
{
	struct Line
	{
		size_t start, end, messageEnd;
		unsigned message;
		ImU32 color;
	};
	std::vector<Line> lines;
	std::string text;
	const float step = ImGui::GetTextLineHeightWithSpacing();
	const float scroll = ImGui::GetScrollY();
	if (scroll < previousScroll && scroll < ImGui::GetScrollMaxY()) follow = false;
	previousScroll = scroll;
	size_t selectionStart = std::string::npos;
	size_t selectionEnd = std::string::npos;
	size_t caretRow = std::string::npos;
	const bool ember = EditorProperties::Instance()->colorMode == COLORMODE::LightsteamEmber;
	float width = ImGui::GetWindowWidth() - 2 * ImGui::GetStyle().WindowPadding.x - ImGui::GetStyle().ScrollbarSize;
	for (unsigned i = 0; i < loggs->Size(collapse); ++i)
	{
		const LOG_SOURCE source = loggs->GetSource(i, collapse);
		if (!showEmber && source == LOG_SOURCE::EMBER) continue;
		if (!showEngine && source == LOG_SOURCE::ENGINE) continue;

		ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_Text);
		switch (loggs->GetType(i, collapse))
		{
			case LOG_TYPE::SUCCESS:
				if (!logSuccess) continue;
				color = ember ? EditorTheme::Success : ImVec4(0, 1, 0, 1);
				break;
			case LOG_TYPE::ATTENTION:
				if (!logAttention) continue;
				color = ember ? EditorTheme::Warning : ImVec4(1, .75f, 0, 1);
				break;
			case LOG_TYPE::ERRO:
				if (!logError) continue;
				color = ember ? EditorTheme::Error : ImVec4(1, 0, 0, 1);
				break;
			case LOG_TYPE::ENGINE:
				if (!logEngine) continue;
				break;
			default:
				color = ember ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled) : ImVec4(.75f, .75f, .75f, 1);
		}

		const char* message = loggs->GetString(i, collapse);
		if (!search.empty() && !ImStristr(message, nullptr, search.c_str(), nullptr)) continue;
		if (!lines.empty()) text += '\n';
		size_t start = text.size();
		if (showTime) text.append(loggs->GetTime(i, collapse)).append(" ");
		if (collapse) text += "[" + std::to_string(loggs->GetCollapseCount(i)) + "] ";
		text += message;
		if (anchor.message == i) selectionStart = text.size() - (std::min)(anchor.fromEnd, text.size() - start);
		if (caret.message == i) selectionEnd = text.size() - (std::min)(caret.fromEnd, text.size() - start);
		for (;;)
		{
			const size_t newline = text.find('\n', start);
			const size_t end = newline == std::string::npos ? text.size() : newline;
			if (caret.message == i && selectionEnd >= start && selectionEnd <= end) caretRow = lines.size();
			lines.push_back({start, end, text.size(), i, ImGui::GetColorU32(color)});
			const float length = ImGui::CalcTextSize(text.data() + start, text.data() + end).x;
			if (length > width) width = length;
			if (newline == std::string::npos) break;
			start = end + 1;
		}
	}
	if (lines.empty())
	{
		if (!search.empty()) ImGui::TextDisabled("No matching messages");
		return;
	}

	const ImVec2 origin = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton("##log", ImVec2(width > 0 ? width : 1, step * lines.size()));
	if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
	const bool dragging = ImGui::IsItemActive();
	if (dragging)
	{
		const ImVec2 mouse = ImGui::GetMousePos();
		const float row = (mouse.y - origin.y) / step;
		caretRow = static_cast<size_t>(std::clamp(row, 0.f, static_cast<float>(lines.size() - 1)));
		const Line& line = lines[caretRow];
		selectionEnd = mouse.y < origin.y ? 0 : text.size();
		if (row >= 0 && row < lines.size())
		{
			const char* remaining = text.data() + line.start;
			if (mouse.x > origin.x)
			{
				ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), mouse.x - origin.x, 0,
					text.data() + line.start, text.data() + line.end, &remaining);
			}
			selectionEnd = remaining - text.data();
		}
		caret = {line.message, line.messageEnd - selectionEnd};
		if (ImGui::IsItemActivated())
		{
			anchor = caret;
			selectionStart = selectionEnd;
		}
		else
		{
			const ImVec2 top = ImGui::GetWindowDrawList()->GetClipRectMin();
			const ImVec2 bottom = ImGui::GetWindowDrawList()->GetClipRectMax();
			if (mouse.y < top.y || mouse.y > bottom.y)
			{
				ImGui::SetScrollY(ImGui::GetScrollY() + (mouse.y < top.y ? -step : step));
			}
			if (mouse.x < top.x || mouse.x > bottom.x)
			{
				ImGui::SetScrollX(ImGui::GetScrollX() + (mouse.x < top.x ? -step : step));
			}
		}
		follow = false;
	}
	if (selectionStart == std::string::npos || selectionEnd == std::string::npos) selectionStart = selectionEnd = 0;
	const size_t first = (std::min)(selectionStart, selectionEnd);
	const size_t last = (std::max)(selectionStart, selectionEnd);
	if (first < last && ImGui::IsWindowFocused() && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
	{
		ImGui::SetClipboardText(text.substr(first, last - first).c_str());
	}

	ImDrawList* draw = ImGui::GetWindowDrawList();
	ImVec2 pos = origin;
	for (const Line& line : lines)
	{
		if (pos.y > draw->GetClipRectMax().y) break;
		if (pos.y + step >= draw->GetClipRectMin().y)
		{
			const char* begin = text.data() + line.start;
			const char* end = text.data() + line.end;
			if (first < last && first <= line.end && last > line.start)
			{
				const float left = first <= line.start ? 0 : ImGui::CalcTextSize(begin, text.data() + first).x;
				const float right = last > line.end ? ImGui::CalcTextSize(begin, end).x + 4
													: ImGui::CalcTextSize(begin, text.data() + last).x;
				draw->AddRectFilled(ImVec2(pos.x + left, pos.y), ImVec2(pos.x + right, pos.y + step),
					ImGui::GetColorU32(ImGuiCol_TextSelectedBg));
			}
			draw->AddText(pos, line.color, begin, end);
		}
		pos.y += step;
	}
	if (follow)
	{
		ImGui::SetScrollHereY(1);
	}
	else if (searchChanged)
	{
		const auto row = std::lower_bound(lines.begin(), lines.end(), readingMessage,
			[](const Line& line, size_t index) { return line.message < index; });
		ImGui::SetScrollY((row - lines.begin()) * step - readingOffset);
	}
	else
	{
		// Prefer a visible selection, otherwise keep the first visible message in place as the search changes.
		size_t row = (std::min)(static_cast<size_t>(scroll / step), lines.size() - 1);
		if (caretRow != std::string::npos && caretRow >= row && origin.y + caretRow * step < draw->GetClipRectMax().y)
		{
			row = caretRow;
		}
		readingMessage = lines[row].message;
		while (row && lines[row - 1].message == readingMessage) --row;
		readingOffset = row * step - scroll;
	}
}

void WindowConsole::ClearLogs()
{
	nextMessage = 0;
	messages.clear();
	anchor = caret = {};
	follow = true;
	previousScroll = 0;
	loggs->Delete();
	loggs = Loggs::Instance();
}

void WindowConsole::ClearGUI()
{
	if (ImGui::Button("Clear"))
	{
		playIssue = {};
		ClearLogs();
	}
}

void WindowConsole::LogGUI()
{
	const bool filtered = !logSuccess || !logError || !logAttention || !logEngine;
	if (filtered)
	{
		const auto& style = ImGui::GetStyle();
		const auto background = style.Colors[ImGuiCol_CheckboxSelectedBg];
		ImGui::PushStyleColor(ImGuiCol_FrameBg, background);
		ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImLerp(background, style.Colors[ImGuiCol_Text], .09f));
		ImGui::PushStyleColor(ImGuiCol_Border, style.Colors[ImGuiCol_CheckMark]);
		ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
	}
	const bool open = ImGui::BeginCombo("##LogTypes", "Log Types", ImGuiComboFlags_WidthFitPreview);
	if (filtered)
	{
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(3);
	}
	if (open)
	{
		ImGui::Checkbox("SUCCESS", &logSuccess);
		ImGui::Checkbox("ERROR", &logError);
		ImGui::Checkbox("ATTENTION", &logAttention);
		ImGui::Checkbox("ENGINE", &logEngine);

		ImGui::EndCombo();
	}
}

void WindowConsole::SourceGUI(const char* source, const char* iconLabel, bool& visible)
{
	const ImTextureID icon = ImGui::GetLabelIcon(iconLabel);
	const float padding = ImGui::GetStyle().FramePadding.y * 0.5f;
	const bool pressed = ImGui::ToggleButton(source, visible, icon, padding);

	ImGui::SetItemTooltip("%s %s messages", visible ? "Hide" : "Show", source);
	if (pressed) visible = !visible;
}

void WindowConsole::LoadFilters(const pugi::xml_node& settings)
{
	showEmber = settings.attribute("showEmber").as_bool(false);
	showEngine = settings.attribute("showEngine").as_bool(false);
}

void WindowConsole::SaveFilters(pugi::xml_node settings) const
{
	if (!settings.attribute("showEmber")) settings.append_attribute("showEmber");
	if (!settings.attribute("showEngine")) settings.append_attribute("showEngine");
	settings.attribute("showEmber") = showEmber;
	settings.attribute("showEngine") = showEngine;
}

void WindowConsole::DrawOptions()
{
	ImGui::Checkbox("Collapse", &collapse);
	ImGui::Checkbox("Time", &showTime);
}
