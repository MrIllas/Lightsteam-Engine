#pragma once

#include "Camera.h"
#include "Tools/ImGuiUtilities.h"

class SceneNavigation
{
public:
	static float Width();
	bool Update(Camera& camera, ImVec2 origin, ImVec2 size, bool hovered, bool& locked);
	void ToggleProjection(Camera& camera);
	void Align(Camera& camera, float3 direction);

private:
	void Animate(Camera& camera);
	float elapsed = 1.f;
	float lens = math::DegToRad(60.f);
	float distance = 10.f;
	Quat start, target;
	bool orbiting = false;
};
