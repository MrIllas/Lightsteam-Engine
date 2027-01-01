#define IMGUI_DEFINE_MATH_OPERATORS
#include "AssetGrid.h"
#include <ImGui/imgui_internal.h>
#include <algorithm>
#include <cmath>

namespace
{
	constexpr float sizes[] = {32, 60, 96, 160, 256};

	// Interpolate between the slider's quarter marks, reserving zero for the list.
	float GridPreviewSize(float zoom)
	{
		const float step = zoom < .25f ? std::max(0.f, (zoom - .01f) / .24f) : zoom * 4;
		const int i = std::min(static_cast<int>(step), 3);
		return std::round(std::lerp(sizes[i], sizes[i + 1], step - i));
	}

	void DrawName(const std::string& name, ImVec2 position, float width, int lines)
	{
		const float lineHeight = ImGui::GetFontSize();
		ImDrawList* draw = ImGui::GetWindowDrawList();
		ImFont* font = ImGui::GetFont();
		const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
		const char* start = name.c_str();
		const char* end = start + name.size();
		for (int line = 0; line < lines && start < end; ++line)
		{
			const char* next = nullptr;
			font->CalcTextSizeA(lineHeight, width, 0, start, end, &next);
			const bool truncate = line + 1 == lines && next < end;
			if (truncate)
			{
				font->CalcTextSizeA(lineHeight, width - ImGui::CalcTextSize("...").x, 0, start, end, &next);
			}
			draw->AddText(position, color, start, next);
			if (truncate)
			{
				draw->AddText({position.x + ImGui::CalcTextSize(start, next).x, position.y}, color, "...");
			}
			start = next;
			position.y += lineHeight;
		}
	}

	void DrawZoomIcon(bool list)
	{
		const float size = ImGui::GetFrameHeight();
		const float unit = size / 10;
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
		if (list)
		{
			for (int y : {2, 5, 8})
			{
				draw->AddLine(pos + ImVec2(unit, y * unit), pos + ImVec2(9 * unit, y * unit), color, unit);
			}
		}
		else
		{
			for (int y : {1, 6})
			{
				for (int x : {1, 6})
				{
					const ImVec2 start = pos + ImVec2(x * unit, y * unit);
					draw->AddRectFilled(start, start + ImVec2(3 * unit, 3 * unit), color);
				}
			}
		}
		ImGui::Dummy({size, size});
	}
}

void AssetGrid::DrawZoom()
{
	ImGui::TextUnformatted("Zoom");
	DrawZoomSlider(180);
}

void AssetGrid::DrawZoomSlider(float width)
{
	DrawZoomIcon(true);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(width);
	ImGui::SliderFloat("##zoom", &zoom, 0.f, 1.f, "", ImGuiSliderFlags_NoInput | ImGuiSliderFlags_NoRoundToFormat);
	ImGui::SameLine();
	DrawZoomIcon(false);
}

void AssetGrid::SetZoom(float value)
{
	zoom = std::isfinite(value) ? std::clamp(value, 0.f, 1.f) : .25f;
}

void AssetGrid::Layout(const std::function<int()>& selectedIndex)
{
	const int previousColumns = columns;
	const float previousRowHeight = rowHeight;
	const bool list = zoom == 0;
	const float width = std::max(1.f, ImGui::GetContentRegionAvail().x);
	preview = list ? 20.f : std::min(GridPreviewSize(zoom), std::max(1.f, width - 4));
	spacing = {4, list ? 2.f : 6.f};
	tile = list ? ImVec2(width, std::max(preview, ImGui::GetFontSize()) + 4) : ImVec2(preview + 4, preview + 8 + 2 * ImGui::GetFontSize());
	columns = std::max(1, static_cast<int>((width + spacing.x) / (tile.x + spacing.x)));
	rowHeight = tile.y + spacing.y;

	// Track the visible assets when a zoom or resize changes the row layout.
	if (previousColumns && (columns != previousColumns || rowHeight != previousRowHeight))
	{
		float scroll = (firstVisible / columns) * rowHeight;
		const int focus = selectedIndex();
		if (focus >= 0)
		{
			const float top = RowTop(focus);
			const float room = std::max(0.f, ImGui::GetWindowHeight() - tile.y);
			scroll = std::clamp(scroll, top - room, top);
		}
		ImGui::SetScrollY(scroll);
	}
	else
	{
		firstVisible = static_cast<int>(ImGui::GetScrollY() / rowHeight) * columns;
	}
}

float AssetGrid::RowTop(int index) const
{
	return float(index / columns) * rowHeight;
}

void AssetGrid::DrawTiles(int count, const std::function<void(int)>& draw, int include) const
{
	// Clip complete, fixed-height rows.
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, spacing);
	ImGuiListClipper clipper;
	clipper.Begin((count + columns - 1) / columns, rowHeight);
	if (include >= 0)
		clipper.IncludeItemByIndex(include / columns);
	while (clipper.Step())
	{
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
		{
			for (int col = 0; col < columns && row * columns + col < count; ++col)
			{
				if (col)
					ImGui::SameLine();
				draw(row * columns + col);
			}
		}
	}
	ImGui::PopStyleVar();
}

bool AssetGrid::AfterLabel(const std::string& name, ImVec2 position) const
{
	return zoom == 0 && ImGui::GetMousePos().x > position.x + preview + 8 + ImGui::CalcTextSize(name.c_str()).x;
}

void AssetGrid::DrawLabel(const std::string& name, ImVec2 position, float reserved) const
{
	if (zoom == 0)
	{
		const float indent = preview + 8;
		const float width = tile.x - indent - reserved;
		if (width > 0)
		{
			DrawName(name, position + ImVec2(indent, (tile.y - ImGui::GetFontSize()) / 2), width, 1);
		}
	}
	else
	{
		DrawName(name, position + ImVec2(2, preview + 6), preview, 2);
	}
}
