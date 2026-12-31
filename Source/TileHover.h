#pragma once

#include <string>

// Decides when a hovered tile plays, at the same pace in the Library and the Vault.
class TileHover
{
public:
	static constexpr double playInterval = 1. / 15;

	// Call on each frame that the tile is hovered. Returns whether it plays.
	bool Play(const std::string& tile, int frame);
	bool Is(const std::string& tile) const { return key == tile; }
	bool Left(int frame) const { return lastFrame != frame; }
	// Whether the mouse has been on a tile for this long.
	bool Rested(double seconds) const;
	// Waits after an error, so it does not repeat on every frame.
	void Postpone();
	const std::string& Key() const { return key; }

private:
	std::string key;
	double start = 0;
	int lastFrame = -1;
};
