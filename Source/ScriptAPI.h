#pragma once
#include <cstdint>

namespace Scripts
{
	// Kept in lockstep with NativeBridge.Api. All pointers are borrowed for one synchronous call.
	struct Frame
	{
		double gameElapsed, worldElapsed, droppedTime;
		int64_t fixedStepCount;
		float gameDelta, worldDelta, wheel;
		int worldFrame, gameGizmos, frame, width, height, steps;
		uint8_t keys[512], mouse[6];
	};
	struct RayQuery
	{
		float origin[3], direction[3], distance;
		int mask, triggers, target, capacity;
	};
	struct RayResult
	{
		const char* owner;
		const char* collider;
		float distance, point[3], normal[3], uv[2];
		int triangle;
	};
	// Finds colliders inside a sphere, box or capsule, or the ones it meets while moving along a direction.
	struct ShapeQuery
	{
		enum Shape : int
		{
			Sphere,
			Box,
			Capsule
		};
		int shape, moves;
		// Capsules use both centres and spheres only the first one.
		float start[3], end[3], halfExtents[3], rotation[4], radius;
		float direction[3], distance;
		int mask, triggers, capacity;
	};
	enum ContactPhase : int
	{
		ContactEnter,
		ContactStay,
		ContactExit
	};
	struct ContactPoint
	{
		// The normal points from the first collider to the second.
		float position[3], normal[3], separation;
	};
	struct ContactEvent
	{
		const char* object[2];
		const char* collider[2];
		const char* shape[2];
		// The object with the body. Empty for a static collider.
		const char* body[2];
		int phase, trigger, firstPoint, pointCount;
		// The impulse on the second collider, and its velocity seen from the first one.
		float impulse[3], relativeVelocity[3];
	};
	struct StepResult
	{
		const ContactEvent* events;
		const ContactPoint* points;
		int eventCount;
	};
	enum BodyAction : int
	{
		GetVelocity,
		SetVelocity,
		GetAngularVelocity,
		SetAngularVelocity,
		AddForce,
		AddTorque,
		AddForceAtPosition,
		MovePosition,
		MoveRotation,
		IsSleeping,
		Sleep,
		WakeUp,
		GetCenterOfMass,
		GetPointVelocity,
		MoveCharacter,
		GetCharacterState
	};
	struct Api
	{
		const uint8_t* (*command)(const uint8_t*, int, int*);
		uint64_t (*lookup)(const char*, int);
		int (*alive)(uint64_t);
		void (*eligibility)(const uint64_t*, uint8_t*, int);
		int (*pose)(uint64_t, int, int, float*);
		int (*cast)(const RayQuery*, const RayResult**);
		int (*project)(uint64_t, const char*, int, float*);
		int (*shape)(const ShapeQuery*, const RayResult**);
		int (*body)(uint64_t, int, float*);
		int (*simulate)(int, StepResult*);
		void (*interpolate)();
	};
	extern const Api api;
	bool RunFrame(Frame& frame);
}
