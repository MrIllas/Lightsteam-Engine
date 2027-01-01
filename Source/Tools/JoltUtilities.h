#pragma once
#include <Jolt/Jolt.h>
#include <Jolt/Math/Quat.h>
#include <Jolt/Math/Vec3.h>

#include "MathGeoLib/include/Math/Quat.h"
#include "MathGeoLib/include/Math/float3.h"

namespace JoltUtilities
{
	// Registers the Jolt types and releases them again. Every other Jolt object must be destroyed first.
	class Library
	{
	public:
		Library();
		~Library();
		Library(const Library&) = delete;
		Library& operator=(const Library&) = delete;
	};

	JPH::Vec3 ToJolt(const float3& value);
	JPH::Quat ToJolt(const Quat& value);
	float3 FromJolt(JPH::Vec3Arg value);
	Quat FromJolt(JPH::QuatArg value);
}
