#pragma once

#include "MathGeoLib/include/MathGeoLib.h"
#include "Nlohmann/json_fwd.hpp"
#include "PostSettings.h"
#include "Pipelines/Polyx/PolyxSettings.h"
#include "ExposureHistory.h"
#include "RenderProfile.h"
#include <string>
#include <memory>
#include <optional>
#include <vector>
#include <unordered_map>
#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Geometry/AABB.h"

class Renderer;
struct TexelProbe;
struct VisualPick;

GraphicsPipeline ProjectGraphicsPipeline();

enum class DrawMode
{
	Shaded,
	Unlit,
	ShadedWireframe,
	Wireframe
};

struct CameraRect
{
	int x, y, width, height;
};

// Scene and Game cameras face +Z. Internal capture passes use the renderer's native basis.
struct CameraLens : public Frustum
{
	bool positiveZ = false;

	float3 WorldRight() const;
	float3x4 ViewMatrix() const;
	float4x4 ViewProjMatrix() const;
	LineSegment UnProjectLineSegment(float x, float y) const;
};

// The raster lens includes guard pixels. The displayed lens is its final crop.
struct CameraMapping
{
	CameraRect output{}, content{};
	int width = 0, height = 0, columns = 0, rows = 0;
	float4 crop = float4(0, 0, 1, 1);
	CameraLens draw, lens;
	float pixelSize = 0;
	// World units per unit of eye depth for a perspective motion step.
	float pixelSlope = 0;
	bool pixelated = false, reduced = false;
	// Motion snapping can remain active while the orthographic lens turns.
	bool snapMotion = false, snap = false;

	static void FitLens(Frustum& lens, float aspect);
	bool RasterPixel(float2 point, int& x, int& y) const;
};

struct CameraOptions
{
	enum class Mode
	{
		MainOnly,
		Always,
		Texture
	};
	enum class Clear
	{
		SolidColor,
		Skybox,
		DepthOnly,
		Preserve
	};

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
	// Draw the scene's effects. Lighting, fog and the physical lens settings below stay either way.
	bool postProcessing = true;
	bool overrideEnvironment = false;
	int debugView = 0;
	float daylight = 0;
	bool physicalCamera = false;
	float aperture = 8, shutterSeconds = 1.f / 125, iso = 100;
	float EV100() const;
	void ApplyPhysicalLens(PostSettings& settings, const Frustum& lens, int height, float frameSeconds) const;
	PolyxViewSettings polyx;

	CameraRect Viewport(int width, int height) const;
};

struct CameraStats
{
	int width = 0, height = 0, visible = 0, culled = 0;
	size_t calls = 0, triangles = 0;
	bool rendered = false;
	int effectiveSamples = 1;
	bool autoExposureActive = false;
	bool effectiveFxaa = false;
	int rasterWidth = 0, rasterHeight = 0;
	bool occlusionActive = false;
	bool rayShadowsActive = false, rayGIActive = false, rayReflectionsActive = false;
	bool temporalActive = false, motionActive = false, lutActive = false, depthOfFieldActive = false;
	bool dynamicActive = false;
};

class Camera
{
public:
	Camera();
	void SyncTransform(class ComponentTransform& transform);
	Camera(const Camera&) = delete;
	Camera& operator=(const Camera&) = delete;
	CameraOptions options;
	std::shared_ptr<const class SceneLighting> environment;
	// The scene's effects from the last frame. The Polyx grid reserves the border that they need.
	std::shared_ptr<const class PostProfile> effects;
	// Keeps the full-screen materials of these effects loaded between frames.
	std::vector<std::shared_ptr<class Material>> postEffects;
	float3 sunDirection = float3::zero;
	float3 sunColor = float3::zero;
	bool showFog = true;
	CameraStats stats;
	// Only temporary raster and presentation cameras carry a fitted grid.
	std::optional<CameraMapping> rasterMapping;
	ExposureHistory metering;
	std::shared_ptr<struct MotionHistory> motion;
	std::shared_ptr<class TextureLease> gradingLut;
	float2 jitter = float2::zero;
	// Storage scale only. Shader inputs and light intensities remain scene-linear.
	float preExposure = 1;
	static constexpr float captureScale = 1.f / 256;
	void AdaptResolution(float milliseconds, uint64_t frame);
	void SyncGraphicsProfile();
	void ResetMotion();
	std::shared_ptr<struct ShadowHistory> shadowHistory;
	std::shared_ptr<struct RayHistory> rayHistory;
	std::unordered_map<std::string, size_t> lodSelections;
	bool requested = false;
	bool captureReflection = false;
	int captureShadowLimit = 0;
	float4 capturePlane = float4(0, 0, 0, 0);
	std::shared_ptr<struct PlanarCapture> planar;
	// Reused by the Polyx pipeline between frames.
	std::shared_ptr<TexelProbe> probe;
	std::shared_ptr<VisualPick> picking;
	StandardQuality Quality() const;
	nlohmann::ordered_json Settings() const;
	void Configure(const nlohmann::ordered_json& data);
	void CopyView(const Camera& source);
	CameraRect Fit(int width, int height);
	GraphicsPipeline Pipeline() const;
	CameraMapping Mapping(int width, int height) const;
	CameraRect Presented(Camera& result, int width, int height) const;
	void TrackTurn(uint64_t frame);
	void ResetExposure();
	void PrepareExposure(const CameraMapping& mapping, int width, int height, float adaptationRate);
	bool Turning() const;
	// Preserve overlays with incompatible viewports use the output depth image.
	bool standardStack = false;
	bool sceneView = false;
	~Camera();

	void LookAt(const float3& spot);
	void Move(const float3& movement);

	void SetRenderer(float2 size);
	void ResizeTarget(float2 size);

	void CullingPlanes(math::Plane (&planes)[6]) const;
	bool ContainsBBox(AABB& bBox);

	LineSegment ScreenPointToRay(float2 screenPos);

	void SetAspectRatio(float aspectRatio);

public:
	float3 position;
	float3 reference;

	CameraLens frustum;
	DrawMode drawMode = DrawMode::Shaded;

	Renderer* renderer = nullptr;

private:
	struct MeteredView
	{
		uint64_t frame = 0;
		int width = 0, height = 0, rasterWidth = 0, rasterHeight = 0;
		bool stopped = true, orthographic = false;
		float aperture = 0, time = 0;
		float3 eye = float3::zero, front = float3::zero, up = float3::zero;
	};
	MeteredView metered;
	std::string graphicsProfileId;
	uint64_t lastScaleFrame = 0;
	float dynamicScale = 1, smoothedTime = 0;
	int stableFrames = 0;
	float3 lastFront = float3::zero, lastUp = float3::zero;
	uint64_t lastViewFrame = 0;
	int settleFrames = 0;
};
