#pragma once

#include <ImGui/imgui.h>
#include <functional>
#include <set>
#include <string>

class AssetGrid;

// Selects the tiles of an asset grid with clicks and a box. The window owns the selection.
class GridSelection
{
public:
	struct Tiles
	{
		int count = 0;
		// Null for a tile that cannot be selected on its own.
		std::function<const std::string*(int)> path;
	};

	GridSelection(std::set<std::string>& selected, std::string& anchor);

	// Ctrl toggles the tile. Shift adds all tiles from the anchor to this one.
	void Click(const Tiles& tiles, int index);

	// Lets a press on a tile start a box.
	void Press() { box.pressed = true; }
	// Call after the last tile. Returns whether the box changed the selection.
	bool UpdateBox(const Tiles& tiles, const AssetGrid& grid, ImVec2 origin);
	void Reset() { box = {}; }
	bool Pressed() const { return box.pressed; }
	bool Active() const { return box.active; }

	// Scrolls the current window while a box or a drag is at its edge.
	void ScrollAtEdges() const;

private:
	// Positions are relative to the first tile, so the rectangle follows scrolling.
	struct Box
	{
		bool pressed = false;
		bool active = false;
		ImVec2 start;
		std::set<std::string> previous;
		std::string previousAnchor;
	};

	void SelectInside(const Tiles& tiles, const AssetGrid& grid, ImVec2 origin);

	std::set<std::string>& selected;
	std::string& anchor;
	Box box;
};
