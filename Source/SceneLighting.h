#pragma once

#include "Graphics.h"
#include "MathGeoLib/include/Math/float3.h"
#include "Resource.h"
#include <filesystem>
#include <vector>

class Camera;
class GameObject;
struct RenderScene;

class SceneLighting
{
public:
	using Json = nlohmann::ordered_json;
	explicit SceneLighting(const Json& values);
	static Json Validate(const Json& values);
	static std::string CreateAsset(const std::filesystem::path& project, const std::string& scenePath, const Json& values);
	static void Collect(const GameObject& root, RenderScene& scene);
	// How the built-in sky draws the sun. A fixed sun is part of its image. The shaders draw
	// a moving disk, and also its glow when there is no atmosphere to scatter the light.
	enum class SkySun
	{
		Fixed,
		Disk,
		DiskAndGlow
	};
	static SkySun DescribeSun(const Camera& camera);
	static void ApplySun(Graphics::ViewData& view, const Camera& camera);
	static float3 SunGlow(const Camera& camera, const float3& ray);
	// Resolve on a temporary view. Authored camera settings survive scene changes.
	static void Resolve(Camera& camera, const RenderScene& scene);
	void Apply(Graphics::ViewData& view, const Json* sky = nullptr) const;
	void ApplyWorld(Graphics::ViewData& view, const Camera& camera) const;
	float4 SkyParameters(float time) const;
	float4 CloudLayer() const;

	std::string skybox;
	std::string sun;
	float daylight;
	bool followSun;
	float3 ambient;
	float3 tint;
	float rotation;
	float exposure;
	float irradianceIntensity;
	float specularIntensity;
	bool atmosphere;
	bool clouds;
	bool volumetricClouds;
	float turbidity;
	float cloudCoverage;
	float cloudSpeed;
	float cloudHeight;
	float cloudDepth;
	float cloudShadows;
	float aerialPerspective;
	bool volumetricFog;
	bool lightShafts;
	float volumeDensity;
	float volumeDistance;
	float shaftStrength;
	struct FogVolume
	{
		float3 center, extents, color;
		float density, fade;
	};
	std::vector<FogVolume> localFog;
	bool dynamicGI;
	bool giAdaptive;
	struct ProbeVolume
	{
		float3 center;
		float spacing;
	};
	std::vector<ProbeVolume> giVolumes;
	float3 giCenter;
	float giSpacing;
	float giStrength;
	float fogDensity;
	float fogHeight;
	float fogFalloff;
	float3 fogColor;
};

// Match LS_SkyRadiance at diffuse roughness, with the cloud cover as a mean layer.
// Live views and lighting bakes share it so both receive the same sky energy.
class DiffuseSky
{
public:
	DiffuseSky(const Camera& camera, const float4& parameters);
	float3 Radiance(const float3& ray) const;

private:
	float3 sun;
	float3 light;
	float3 multiple;
	float aerosol;
	float cover;
	float day;
};
