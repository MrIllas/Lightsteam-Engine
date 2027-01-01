#define IMGUI_DEFINE_MATH_OPERATORS
#include "GridSelection.h"
#include "AssetGrid.h"
#include <ImGui/imgui_internal.h>
#include <algorithm>

GridSelection::GridSelection(std::set<std::string>& selection, std::string& first) : selected(selection), anchor(first)
{
}

void GridSelection::Click(const Tiles& tiles, int index)
{
	const ImGuiIO& io = ImGui::GetIO();
	const std::string path = *tiles.path(index);
	if (io.KeyShift && !anchor.empty())
	{
		for (int start = 0; start < tiles.count; ++start)
		{
			const std::string* candidate = tiles.path(start);
			if (!candidate || *candidate != anchor)
				continue;
			for (int i = std::min(start, index); i <= std::max(start, index); ++i)
			{
				const std::string* between = tiles.path(i);
				if (between)
					selected.insert(*between);
			}
			return;
		}
	}
	if (!io.KeyCtrl)
		selected.clear();
	if (!selected.erase(path))
		selected.insert(path);
	anchor = path;
}

bool GridSelection::UpdateBox(const Tiles& tiles, const AssetGrid& grid, ImVec2 origin)
{
	const ImGuiIO& io = ImGui::GetIO();
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	const ImGuiID id = ImGui::GetID("##box");
	bool changed = false;
	// Every tile has been drawn. IsAnyItemHovered would also report an item left during the previous frame.
	const bool empty = ImGui::IsWindowHovered() && !ImGui::GetCurrentContext()->HoveredId;
	if (ImGui::IsMouseClicked(0) && (empty || box.pressed))
	{
		box = {true, false, io.MouseClickedPos[0] - origin, selected, anchor};
		if (empty)
		{
			if (!io.KeyCtrl && !io.KeyShift)
			{
				selected.clear();
				anchor.clear();
				changed = true;
			}
			// Owning the mouse keeps the drag from moving an undocked window.
			ImGui::SetActiveID(id, window);
			ImGui::FocusWindow(window);
		}
	}
	if (!box.pressed)
		return changed;

	const bool cancelled = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	if (cancelled || !ImGui::IsMouseDown(0))
	{
		if (cancelled)
		{
			selected = box.previous;
			anchor = box.previousAnchor;
		}
		if (ImGui::GetActiveID() == id)
			ImGui::ClearActiveID();
		box = {};
		return changed;
	}
	if (!box.active)
	{
		// Until the drag starts, a press on a list row can still become a click.
		if (ImGui::GetActiveID() == id)
			ImGui::KeepAliveID(id);
		if (!ImGui::IsMouseDragPastThreshold(0))
			return changed;
		box.active = true;
	}
	if (ImGui::GetActiveID() != id)
		ImGui::SetActiveID(id, window);
	ImGui::KeepAliveID(id);
	SelectInside(tiles, grid, origin);
	ScrollAtEdges();
	return true;
}

void GridSelection::SelectInside(const Tiles& tiles, const AssetGrid& grid, ImVec2 origin)
{
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 end = io.MousePos - origin;
	const ImRect area(ImMin(box.start, end), ImMax(box.start, end));
	const ImVec2 cell = grid.tile + grid.spacing;
	const int firstRow = std::max(0, static_cast<int>(area.Min.y / cell.y));
	const int lastRow = std::min((tiles.count - 1) / grid.columns, static_cast<int>(area.Max.y / cell.y));

	selected.clear();
	if (io.KeyCtrl || io.KeyShift)
		selected = box.previous;
	anchor.clear();
	for (int i = firstRow * grid.columns; i < tiles.count && i < (lastRow + 1) * grid.columns; ++i)
	{
		const std::string* path = tiles.path(i);
		const ImVec2 position(i % grid.columns * cell.x, i / grid.columns * cell.y);
		if (!path || !area.Overlaps(ImRect(position, position + grid.tile)))
			continue;
		if (anchor.empty())
			anchor = *path;
		if (io.KeyCtrl && box.previous.contains(*path))
			selected.erase(*path);
		else
			selected.insert(*path);
	}

	ImDrawList* draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(origin + area.Min, origin + area.Max, ImGui::GetColorU32(ImGuiCol_HeaderHovered, .35f));
	draw->AddRect(origin + area.Min, origin + area.Max, ImGui::GetColorU32(ImGuiCol_HeaderActive));
}

void GridSelection::ScrollAtEdges() const
{
	const ImGuiIO& io = ImGui::GetIO();
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	// A box selection continues outside the view. A drag scrolls only the view under the mouse.
	if (!box.active && !window->InnerRect.Contains(io.MousePos))
		return;

	// Scroll faster as the mouse moves further past the edge.
	const float margin = ImGui::GetFontSize();
	const float above = window->InnerRect.Min.y + margin - io.MousePos.y;
	const float below = io.MousePos.y - window->InnerRect.Max.y + margin;
	const float distance = above > 0 ? -above : std::max(0.f, below);
	if (distance != 0)
		ImGui::SetScrollY(std::clamp(window->Scroll.y + distance * 12 * io.DeltaTime, 0.f, window->ScrollMax.y));
}

void GridSelection::Press()
{
	box.pressed = true;
}

void GridSelection::Reset()
{
	box = {};
}

bool GridSelection::Pressed() const
{
	return box.pressed;
}

bool GridSelection::Active() const
{
	return box.active;
}
