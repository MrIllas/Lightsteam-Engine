#pragma once
#include "Graphics.h"

namespace Animation { struct Influence; }
namespace Graphics
{
	struct JointData
	{
		float position[12], normal[12];
	};
	bool ComputeSkin(Handle& handle, const std::vector<VertexData>& vertices, const std::vector<uint32_t>& indices,
		const std::vector<Animation::Influence>& influences, const std::vector<JointData>& joints, bool updateSource,
		bool updateVertices = false);
	uint64_t SkinDispatches();
}
