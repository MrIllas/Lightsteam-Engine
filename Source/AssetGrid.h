#pragma once

#include <ImGui/imgui.h>
#include <functional>
#include <string>

class AssetGrid
{
public:
	void DrawZoom();
	void SetZoom(float value);
	void SetPreviewSize(float pixels);
	void Layout(const std::function<int()>& selectedIndex);
	void DrawLabel(const std::string& name, ImVec2 position, float reserved = 0) const;

	float zoom = .25f;
	float preview = 0;
	ImVec2 tile, spacing;
	int columns = 0;
	float rowHeight = 0;

private:
	int firstVisible = 0;
};
