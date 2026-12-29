#pragma once

#include "Graphics.h"
#include "PostSettings.h"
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
	bool rayShadows, rayReflections, rayGI, rayHalfResolution;
	int raySamples;
	float rayDistance, raySunAngle;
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
	int volumeSteps;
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
	int giBudget;
	float giStrength;
	PostSettings fog;
};
