#pragma once

#include "MathGeoLib/include/MathGeoLib.h"
#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Geometry/AABB.h"

class Renderer;

enum class DrawMode { Shaded, Unlit, ShadedWireframe, Wireframe };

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

	void SetRenderer(float2 size);
	void ResizeTarget(float2 size);

	void CullingPlanes(math::Plane (&planes)[6]) const;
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
	DrawMode drawMode = DrawMode::Shaded;

	Renderer* renderer = nullptr;
};
