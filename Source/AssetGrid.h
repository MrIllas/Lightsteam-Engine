#pragma once

#include <ImGui/imgui.h>
#include <functional>
#include <string>

class AssetGrid
{
public:
	void DrawZoom();
	void DrawZoomSlider(float width);
	void SetZoom(float value);
	void Layout(const std::function<int()>& selectedIndex);
	// Draws the tiles in view. An included tile is drawn even when it has scrolled away.
	void DrawTiles(int count, const std::function<void(int)>& draw, int include = -1) const;
	void DrawLabel(const std::string& name, ImVec2 position, float reserved = 0) const;
	// A list row is wider than its content. Whether the mouse is in the space after the name.
	bool AfterLabel(const std::string& name, ImVec2 position) const;
	float RowTop(int index) const;

	float zoom = .25f;
	float preview = 0;
	ImVec2 tile, spacing;
	int columns = 0;
	float rowHeight = 0;

private:
	int firstVisible = 0;
};
