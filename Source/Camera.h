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

	void Look(const float3& position, const float3& reference, bool rotateAroundReference);
	void LookAt(const float3& spot);
	void Move(const float3& movement);

	// Quat GetRotationQuat();

	float* GetViewMatrix();
	float* GetProjectionMatrix();
	CameraMatrices GetMatrices();

	void SetRenderer(float2 size);
	void ResizeTarget(float2 size);

	bool ContainsBBox(AABB& bBox);

	LineSegment ScreenPointToRay(float2 screenPos);

	void SetAspectRatio(float aspectRatio);


public:
	float4x4 projectionMatrix;
	float4x4 viewMatrix;

	float3 x, y, z;
	float3 position;
	float3 reference;

	Frustum frustum;

	Renderer* renderer = nullptr;
};
