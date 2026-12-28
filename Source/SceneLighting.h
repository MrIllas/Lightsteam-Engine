#pragma once

#include "Graphics.h"
#include "PostSettings.h"
#include "MathGeoLib/include/Math/float3.h"
#include "Resource.h"
#include <filesystem>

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
	PostSettings fog;
};
