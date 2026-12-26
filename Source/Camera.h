#pragma once

#include "MathGeoLib/include/MathGeoLib.h"
#include "Nlohmann/json_fwd.hpp"
#include <string>
#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Geometry/AABB.h"

class Renderer;

enum class DrawMode { Shaded, Unlit, ShadedWireframe, Wireframe };

struct CameraRect
{
	int x, y, width, height;
};

struct CameraOptions
{
	enum class Mode { MainOnly, Always, Texture };
	enum class Clear { SolidColor, Skybox, DepthOnly, Preserve };

	Mode mode = Mode::MainOnly;
	Clear clear = Clear::SolidColor;
	float4 background = float4(.5f, .5f, .5f, 1);
	std::string skybox, target;
	float depth = 0;
	int mask = -1;
	bool culling = true;
	int aspect = 0;
	float ratio = 16.f / 9;
	float4 rect = float4(0, 0, 1, 1);
	float fov = 60, orthoSize = 5;

	CameraRect Viewport(int width, int height) const;
};

struct CameraStats
{
	int width = 0, height = 0, visible = 0, culled = 0;
	size_t calls = 0, triangles = 0;
	bool rendered = false;
};

class Camera
{
public:
	Camera();
	Camera(const Camera&) = delete;
	Camera& operator=(const Camera&) = delete;
	CameraOptions options;
	CameraStats stats;
	bool requested = false;
	nlohmann::ordered_json Settings() const;
	void Configure(const nlohmann::ordered_json& data);
	void CopyView(const Camera& source);
	CameraRect Fit(int width, int height);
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
