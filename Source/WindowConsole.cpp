#include "WindowConsole.h"
#include "WindowCodeEditor.h"

#include "Loggs.h"
#include "ModuleEditor.h"
#include "ImGuiUtilities.h"
#include "External/PugiXml/src/pugixml.hpp"
#include <format>
#include <vector>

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
	if (loggs->Size() > lastSize)
	{
		lastSize = loggs->Size();
		scrollDown = true;
	}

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
		if (previousView != view()) anchor = caret = 0;

		DrawPlayIssue();
		if (ImGui::BeginChild("TextArea", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar))
		{
			DrawLogText();
		}
		ImGui::EndChild();
	}
	ImGui::End();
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

void WindowConsole::DrawLogText()
{
	struct Line
	{
		size_t start, end;
		ImU32 color;
	};
	std::vector<Line> lines;
	std::string text;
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

		if (!lines.empty()) text += '\n';
		size_t start = text.size();
		if (showTime) text.append(loggs->GetTime(i, collapse)).append(" ");
		if (collapse) text += "[" + std::to_string(loggs->GetCollapseCount(i)) + "] ";
		text += loggs->GetString(i, collapse);
		for (;;)
		{
			const size_t newline = text.find('\n', start);
			const size_t end = newline == std::string::npos ? text.size() : newline;
			lines.push_back({start, end, ImGui::GetColorU32(color)});
			const float length = ImGui::CalcTextSize(text.data() + start, text.data() + end).x;
			if (length > width) width = length;
			if (newline == std::string::npos) break;
			start = end + 1;
		}
	}
	if (lines.empty()) return;

	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float step = ImGui::GetTextLineHeightWithSpacing();
	ImGui::InvisibleButton("##log", ImVec2(width > 0 ? width : 1, step * lines.size()));
	if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
	const bool dragging = ImGui::IsItemActive();
	if (dragging)
	{
		const ImVec2 mouse = ImGui::GetMousePos();
		const int row = static_cast<int>((mouse.y - origin.y) / step);
		caret = mouse.y < origin.y ? 0 : text.size();
		if (mouse.y >= origin.y && row < static_cast<int>(lines.size()))
		{
			const Line& line = lines[row];
			const char* remaining = text.data() + line.start;
			if (mouse.x > origin.x)
			{
				ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), mouse.x - origin.x, 0,
					text.data() + line.start, text.data() + line.end, &remaining);
			}
			caret = remaining - text.data();
		}
		if (ImGui::IsItemActivated()) anchor = caret;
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
		scrollDown = false;
	}
	const size_t first = anchor < caret ? anchor : caret;
	const size_t last = anchor < caret ? caret : anchor;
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
	if (scrollDown)
	{
		ImGui::SetScrollHereY(1);
		scrollDown = false;
	}
}

void WindowConsole::ClearGUI()
{
	if (ImGui::Button("Clear"))
	{
		playIssue = {};
		anchor = caret = 0;
		lastSize = 0;
		loggs->Delete();
		loggs = loggs->Instance();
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
