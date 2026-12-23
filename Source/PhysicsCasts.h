#pragma once
#include "ScriptAPI.h"

#include <vector>

class PhysicsWorld;

// Finds colliders along rays, inside shapes and along the path of moving shapes.
namespace PhysicsCasts
{
	void Ray(PhysicsWorld& world, const Scripts::RayQuery& query, std::vector<Scripts::RayResult>& results);
	void Shape(PhysicsWorld& world, const Scripts::ShapeQuery& query, std::vector<Scripts::RayResult>& results);
}
