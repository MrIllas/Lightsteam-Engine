#pragma once

#include "MathGeoLib/include/Geometry/LineSegment.h"

class Camera;
class GameObject;
struct SceneGrid;

struct ScenePlacement
{
	enum class Target
	{
		Surface,
		Grid,
		Distance
	};
	float3 point, normal;
	Target target;

	static ScenePlacement Trace(GameObject& root, const Camera& camera, const SceneGrid& grid, const LineSegment& ray);
	void Preview(const Camera& camera) const;
	void Apply(GameObject& object) const;
};
