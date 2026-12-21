#include "WindowConsole.h"

#include "Loggs.h"
#include "ModuleEditor.h"
#include <vector>

WindowConsole::WindowConsole(bool enabled) : Window(enabled)
{
	name = "Console";

	loggs = Loggs::Instance();
}

WindowConsole::~WindowConsole()
{
	loggs->Delete();
}

void WindowConsole::Update()
{
	if (loggs->Size() > lastSize)
	{
		lastSize = loggs->Size();
		scrollDown = true;
	}

	if (ImGui::Begin(name.c_str(), &enabled))
	{
		const auto view = [&]() {
			return showTime | (collapse << 1) | (logError << 2) | (logAttention << 3)
				| (logEngine << 4) | (logSuccess << 5);
		};
		const int previousView = view();
		ClearGUI();
		ImGui::SameLine();
		LogGUI();
		ImGui::SameLine();
		OptionsGUI();
		if (previousView != view()) anchor = caret = 0;

		if (ImGui::BeginChild("TextArea", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar))
			DrawLogText();
		ImGui::EndChild();

	}
	ImGui::End();
}

void WindowConsole::DrawLogText()
{
	struct Line { size_t start, end; ImU32 color; };
	std::vector<Line> lines;
	std::string text;
	const bool ember = EditorProperties::Instance()->colorMode == COLORMODE::LightsteamEmber;
	float width = ImGui::GetWindowWidth() - 2 * ImGui::GetStyle().WindowPadding.x - ImGui::GetStyle().ScrollbarSize;
	for (unsigned i = 0; i < loggs->Size(collapse); ++i)
	{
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
				ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), mouse.x - origin.x, 0,
					text.data() + line.start, text.data() + line.end, &remaining);
			caret = remaining - text.data();
		}
		if (ImGui::IsItemActivated()) anchor = caret;
		else
		{
			const ImVec2 top = ImGui::GetWindowDrawList()->GetClipRectMin();
			const ImVec2 bottom = ImGui::GetWindowDrawList()->GetClipRectMax();
			if (mouse.y < top.y || mouse.y > bottom.y)
				ImGui::SetScrollY(ImGui::GetScrollY() + (mouse.y < top.y ? -step : step));
			if (mouse.x < top.x || mouse.x > bottom.x)
				ImGui::SetScrollX(ImGui::GetScrollX() + (mouse.x < top.x ? -step : step));
		}
		scrollDown = false;
	}
	const size_t first = anchor < caret ? anchor : caret;
	const size_t last = anchor < caret ? caret : anchor;
	if (first < last && ImGui::IsWindowFocused() && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C))
		ImGui::SetClipboardText(text.substr(first, last - first).c_str());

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
		anchor = caret = 0;
		lastSize = 0;
		loggs->Delete();
		loggs = loggs->Instance();
	}
}

void WindowConsole::LogGUI()
{
	if (ImGui::Button("Log Types")) ImGui::OpenPopup("Log Types");

	if (ImGui::BeginPopup("Log Types"))
	{
		ImGui::Checkbox("SUCCESS", &logSuccess);
		ImGui::Checkbox("ERROR", &logError);
		ImGui::Checkbox("ATTENTION", &logAttention);
		ImGui::Checkbox("ENGINE", &logEngine);

		ImGui::EndPopup();
	}
}

void WindowConsole::OptionsGUI()
{
	if (ImGui::Button("Options")) ImGui::OpenPopup("Options");

	if (ImGui::BeginPopup("Options"))
	{
		ImGui::Checkbox("Collapse", &collapse);
		ImGui::Checkbox("Time", &showTime);

		ImGui::EndPopup();
	}
}
