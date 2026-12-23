#pragma once

#include "MathGeoLib/include/MathGeoLib.h"
#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Geometry/AABB.h"

class Renderer;

// Shader-ready matrices for one view. Compute once and share across its draws.
struct CameraMatrices
{
	float4x4 view;
	float4x4 projection;
};

class Camera
{
public:
	Camera();
	~Camera();

	void Look(const float3& Position, const float3& Reference, bool RotateAroundReference);
	void LookAt(const float3& Spot);
	void Move(const float3& Movement);

	//Quat GetRotationQuat();

	float* GetViewMatrix(); 
	float* GetProjectionMatrix();
	CameraMatrices GetMatrices();

	void SetRenderer(float2 size);
	void ResizeTarget(float2 size);

	bool ContainsBBox(AABB& bBox);

	LineSegment ScreenPointToRay(float2 screenPos);

	void SetAspectRatio(float aspectRatio);



public:
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;

	float3 X, Y, Z;
	float3 Position;
	float3 Reference;

	Frustum frustum;

	Renderer* renderer = nullptr;
};

