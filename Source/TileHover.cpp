#include "TileHover.h"
#include <ImGui/imgui.h>

bool TileHover::Play(const std::string& tile, int frame)
{
	constexpr double delay = .32;
	lastFrame = frame;
	if (key != tile)
	{
		key = tile;
		start = ImGui::GetTime();
	}
	return Rested(delay) && !ImGui::GetDragDropPayload();
}

bool TileHover::Rested(double seconds) const
{
	return !key.empty() && ImGui::GetTime() - start >= seconds;
}

void TileHover::Postpone()
{
	start = ImGui::GetTime() + 60;
}

bool TileHover::Is(const std::string& tile) const
{
	return key == tile;
}

bool TileHover::Left(int frame) const
{
	return lastFrame != frame;
}

const std::string& TileHover::Key() const
{
	return key;
}
