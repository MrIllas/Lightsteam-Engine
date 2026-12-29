#pragma once
#include "Animation.h"

struct Vertex;

namespace Animation
{
	std::string Canonical(std::string name);
	void Retarget(const Rig& source, Rig& destination, const Json& profile, const Rig* reference = nullptr);
	void PoseVertices(std::vector<Vertex>& vertices, const Skin& skin, const std::vector<float4x4>& world, const Clip* clip, float time);
}
