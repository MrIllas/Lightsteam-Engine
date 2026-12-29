#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "MathGeoLib/include/Math/float2.h"

class Camera;
struct CameraMapping;
struct RenderScene;

// One outstanding, single-use pick per view. No renderer or scene pointers cross the frame fence.
struct VisualPick
{
	VisualPick() = default;
	VisualPick(const VisualPick&) = delete;
	VisualPick& operator=(const VisualPick&) = delete;
	~VisualPick();

	void Request(int x, int y, int columns = 1, int rows = 1);
	bool RequestScreen(const CameraMapping& mapping, float2 point, float2 scale = float2(1, 1));
	void MapScreen(const CameraMapping& mapping);
	void Render(Camera& camera, float2 size, const RenderScene& scene, const std::vector<size_t>& visible);
	bool Poll(std::string& uuid);
	bool Poll(std::vector<std::string>& hits);
	void Cancel();

private:
	int x = 0, y = 0;
	int columns = 1, rows = 1;
	float2 screen = float2::zero;
	bool mapScreen = false;
	bool requested = false;
	bool miss = false;
	uint32_t pending = 0;
	std::vector<std::string> objects;
};
