#pragma once

#include "Resource.h"
#include "MathGeoLib/include/Math/float4.h"
#include <array>
#include <vector>

// The same six faces and bottom-up UV convention as the background shader.
class SkyFaces
{
public:
	static std::array<uint64_t, 6> Revisions(const nlohmann::ordered_json& values);
	bool Load(const nlohmann::ordered_json& values);
	float3 Sample(const float3& d) const;

private:
	struct Face
	{
		int width = 0, height = 0;
		std::vector<float4> pixels;
	};
	std::array<Face, 6> faces;
};
