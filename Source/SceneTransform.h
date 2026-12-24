#pragma once

#include "SceneSettings.h"
#include <vector>

class SceneTransform
{
public:
	void Draw(const SceneSettings& settings, uint64_t generation);
	bool Dragging() const;

private:
	struct Pose
	{
		std::string id;
		float3 position, angles, scale, world;
		Quat rotation, parentRotation;
		float4x4 inverseParent;
	};

	bool Prepare(const SceneSettings& settings, const std::vector<GameObject*>& objects);
	void Apply(const SceneSettings& settings, const std::vector<GameObject*>& objects, bool restore);

	std::vector<Pose> initial;
	float3 origin, position, scale, initialScale;
	Quat basis, rotation;
	bool dragging = false;
	bool cancelled = false;
	uint64_t scene = 0;
};
