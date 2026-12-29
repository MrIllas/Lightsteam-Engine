#include "SceneLighting.h"
#include "LSUUID.h"
#include "GameConfig.h"
#include "Camera.h"
#include "CameraAsset.h"
#include "GameObject.h"
#include "Material.h"
#include "Renderer.h"

#include <cmath>

namespace
{
	float3 Color(const SceneLighting::Json& data)
	{
		return float3(data.at(0), data.at(1), data.at(2));
	}

	bool VectorInRange(const SceneLighting::Json& data, float minimum, float maximum)
	{
		if (!data.is_array() || data.size() != 3) return false;
		for (const auto& value : data)
		{
			if (!value.is_number() || !(value >= minimum && value <= maximum)) return false;
		}
		return true;
	}

	bool ValidVolumes(const SceneLighting::Json& volumes, bool fog)
	{
		const int maximum = fog ? Graphics::fogVolumeCount : Graphics::detailVolumeCount;
		if (!volumes.is_array() || volumes.size() > size_t(maximum)) return false;
		for (const auto& entry : volumes)
		{
			if (!entry.is_object() || !entry.contains("center") || !VectorInRange(entry.at("center"), -1e6f, 1e6f))
				return false;
			auto scalar = [&](const char* key, float minimum, float maximum)
			{
				return entry.contains(key) && entry.at(key).is_number() &&
					entry.at(key) >= minimum && entry.at(key) <= maximum;
			};
			if (fog)
			{
				if (entry.size() != 5 || !entry.contains("extents") || !VectorInRange(entry.at("extents"), .001f, 1e6f) ||
					!entry.contains("color") || !VectorInRange(entry.at("color"), 0, 1) ||
					!scalar("density", 0, 2) || !scalar("fade", 0, 1)) return false;
			}
			else if (entry.size() != 2 || !scalar("spacing", .1f, 1000)) return false;
		}
		return true;
	}
}

SceneLighting::Json SceneLighting::Validate(const Json& values)
{
	Json result = {{"rayShadows", false}, {"rayReflections", false}, {"rayGI", false},
		{"rayHalfResolution", true}, {"raySamples", 1}, {"rayDistance", 80.f}, {"raySunAngle", .53f},
		{"version", 1}, {"skybox", ""}, {"sun", ""}, {"followSun", true},
		{"daylight", 1.f}, {"rotation", 0.f}, {"exposure", 1.f}, {"tint", {1.f, 1.f, 1.f}},
		{"ambient", {.35f, .37f, .42f}}, {"irradianceIntensity", .65f}, {"specularIntensity", 1.f},
		{"atmosphere", false}, {"clouds", false}, {"turbidity", 2.f}, {"cloudCoverage", .5f}, {"cloudSpeed", .02f},
		{"volumetricClouds", false}, {"cloudHeight", 350.f}, {"cloudDepth", 90.f},
		{"cloudShadows", 0.f}, {"aerialPerspective", 0.f},
		{"volumetricFog", false}, {"lightShafts", false}, {"volumeDensity", .015f}, {"volumeDistance", 80.f},
		{"shaftStrength", 1.f}, {"volumeSteps", 16}, {"localFog", Json::array()},
		{"dynamicGI", false}, {"giCenter", {0.f, 2.f, 0.f}}, {"giSpacing", 3.f}, {"giBudget", 5}, {"giStrength", 1.f},
		{"giAdaptive", false}, {"giVolumes", Json::array()},
		{"fogDensity", 0.f}, {"fogHeight", 0.f}, {"fogFalloff", .1f}, {"fogColor", {.7f, .78f, .87f}}};
	if (!values.is_object()) throw std::runtime_error("Expected a Lighting asset.");
	for (const auto& [key, value] : values.items())
	{
		if (!result.contains(key)) throw std::runtime_error("Unknown lighting setting " + key);
		const auto& expected = result.at(key);
		bool valid = false;
		if (key == "version") valid = value.is_number_integer() && value == 1;
		else if (key == "raySamples") valid = value.is_number_integer() && value >= 1 && value <= 8;
		else if (key == "volumeSteps") valid = value.is_number_integer() && value >= 4 && value <= 64;
		else if (key == "giBudget") valid = value.is_number_integer() && value >= 1 && value <= Graphics::irradianceCapacity;
		else if (key == "localFog" || key == "giVolumes") valid = ValidVolumes(value, key == "localFog");
		else if (expected.is_boolean()) valid = value.is_boolean();
		else if (expected.is_string())
		{
			valid = value.is_string() && value.get_ref<const std::string&>().find_first_of("/\\\r\n") == std::string::npos;
		}
		else if (expected.is_array())
		{
			valid = value.is_array() && value.size() == 3;
			for (const auto& v : value)
			{
				if (key == "giCenter") valid = valid && v.is_number() && std::abs(v.get<float>()) <= 1e6f;
				else valid = valid && v.is_number() && v >= 0 && v <= 1;
			}
		}
		else if (value.is_number())
		{
			const float v = value.get<float>();
			if (key == "fogHeight" || key == "rotation") valid = std::abs(v) <= 1e6f;
			else if (key == "rayDistance") valid = v >= .1f && v <= 10000;
			else if (key == "raySunAngle") valid = v >= 0 && v <= 30;
			else if (key == "turbidity") valid = v >= 1 && v <= 10;
			else if (key == "cloudSpeed") valid = std::abs(v) <= 1;
			else if (key == "cloudCoverage" || key == "cloudShadows" || key == "aerialPerspective") valid = v >= 0 && v <= 1;
			else if (key == "cloudHeight" || key == "cloudDepth") valid = v >= 1 && v <= 100000;
			else if (key == "volumeDensity") valid = v >= 0 && v <= 2;
			else if (key == "volumeDistance") valid = v >= .1f && v <= 10000;
			else if (key == "giSpacing") valid = v >= .1f && v <= 1000;
			else
			{
				float limit = 64;
				if (key == "daylight") limit = 8;
				if (key == "fogDensity") limit = 2;
				if (key == "fogFalloff") limit = 10;
				valid = v >= 0 && v <= limit;
			}
		}
		if (!valid) throw std::runtime_error("Invalid lighting setting " + key);
		result[key] = value;
	}
	return result;
}

std::string SceneLighting::CreateAsset(const std::filesystem::path& project, const std::string& scenePath, const Json& values)
{
	namespace fs = std::filesystem;
	fs::path scene(std::u8string(scenePath.begin(), scenePath.end()));
	auto base = scene.parent_path() / scene.stem();
	for (unsigned i = 0; i < 10000; ++i)
	{
		auto path = base;
		if (i) path += " " + std::to_string(i);
		path += ".lighting";
		auto meta = path;
		meta += ".meta";
		if (fs::exists(project / path) || fs::exists(project / meta)) continue;
		auto id = LS_UUID::Generate();
		const auto utf8 = path.generic_u8string();
		const auto filename = path.stem().u8string();
		Json metadata = {{"Asset Filepath", std::string(utf8.begin(), utf8.end())}, {"Project Filepath", ""},
			{"UUID", id}, {"Name", std::string(filename.begin(), filename.end())}, {"Version", "1"},
			{"Type", int(RESOURCE_TYPE::LIGHTING)}};
		GameFiles::Write(project / path, Validate(values).dump(4));
		try
		{
			GameFiles::Write(project / meta, metadata.dump(4));
		}
		catch (...)
		{
			std::error_code ignored;
			fs::remove(project / path, ignored);
			throw;
		}
		return id;
	}
	throw std::runtime_error("Choose another name for the scene lighting.");
}

SceneLighting::SceneLighting(const Json& data)
{
	skybox = data.at("skybox").get<std::string>();
	sun = data.at("sun").get<std::string>();
	daylight = data.at("daylight");
	followSun = data.at("followSun");
	ambient = Color(data.at("ambient"));
	tint = Color(data.at("tint"));
	rotation = data.at("rotation");
	exposure = data.at("exposure");
	irradianceIntensity = data.at("irradianceIntensity");
	specularIntensity = data.at("specularIntensity");
	rayShadows = data.at("rayShadows");
	rayReflections = data.at("rayReflections");
	rayGI = data.at("rayGI");
	rayHalfResolution = data.at("rayHalfResolution");
	raySamples = data.at("raySamples");
	rayDistance = data.at("rayDistance");
	raySunAngle = data.at("raySunAngle");
	atmosphere = data.at("atmosphere");
	clouds = data.at("clouds");
	turbidity = data.at("turbidity");
	cloudCoverage = data.at("cloudCoverage");
	cloudSpeed = data.at("cloudSpeed");
	volumetricClouds = data.at("volumetricClouds");
	cloudHeight = data.at("cloudHeight");
	cloudDepth = data.at("cloudDepth");
	cloudShadows = data.at("cloudShadows");
	aerialPerspective = data.at("aerialPerspective");
	volumetricFog = data.at("volumetricFog");
	lightShafts = data.at("lightShafts");
	volumeDensity = data.at("volumeDensity");
	volumeDistance = data.at("volumeDistance");
	shaftStrength = data.at("shaftStrength");
	volumeSteps = data.at("volumeSteps");
	for (const auto& region : data.at("localFog"))
	{
		if (region.at("density") > 0)
			localFog.push_back({Color(region.at("center")), Color(region.at("extents")), Color(region.at("color")),
				region.at("density").get<float>(), region.at("fade").get<float>()});
	}
	dynamicGI = data.at("dynamicGI");
	giAdaptive = data.at("giAdaptive");
	for (const auto& region : data.at("giVolumes"))
		giVolumes.push_back({Color(region.at("center")), region.at("spacing").get<float>()});
	giCenter = Color(data.at("giCenter"));
	giSpacing = data.at("giSpacing");
	giBudget = data.at("giBudget");
	giStrength = data.at("giStrength");
	fog.fogDensity = data.at("fogDensity");
	fog.fogHeight = data.at("fogHeight");
	fog.fogFalloff = data.at("fogFalloff");
	fog.fogColor = data.at("fogColor").get<std::array<float, 3>>();
}

void SceneLighting::Collect(const GameObject& root, RenderScene& scene)
{
	if (root.lighting.empty()) return;
	auto* asset = CameraAsset::Find(root.lighting, RESOURCE_TYPE::LIGHTING);
	if (!asset || !asset->problem.empty() || asset->GetProjectFile().empty()) return;
	try
	{
		scene.lighting = asset->Lighting();
	}
	catch (const std::exception& e)
	{
		asset->problem = e.what();
		LOG(LOG_TYPE::ERRO, "Invalid scene lighting. %s", e.what());
		return;
	}
	const auto& lighting = *scene.lighting;
	scene.ambient = lighting.ambient;
	float brightest = -1;
	for (size_t i = 0; i < scene.lights.size(); ++i)
	{
		const auto& light = scene.lights[i];
		if (light.position[3] != 0) continue;
		const auto* owner = scene.lightOwners[i];
		const bool selected = owner && owner->uuid == lighting.sun;
		const float power = light.color[0] + light.color[1] + light.color[2];
		const unsigned id = unsigned(light.spot[3]);
		if (!selected && (power < brightest || (power == brightest && id >= scene.sunId))) continue;
		brightest = power;
		scene.sunId = id;
		scene.sunDirection = -float3(light.direction[0], light.direction[1], light.direction[2]);
		scene.sunColor = float3(light.color[0], light.color[1], light.color[2]);
		if (selected) break;
	}
}

void SceneLighting::Resolve(Camera& camera, const RenderScene& scene)
{
	camera.environment = camera.options.overrideEnvironment ? nullptr : scene.lighting;
	if (!camera.environment) return;
	const auto& lighting = *camera.environment;
	camera.options.skybox = lighting.skybox;
	camera.options.daylight = lighting.daylight;
	camera.options.post.fogColor = lighting.fog.fogColor;
	camera.options.post.fogDensity = lighting.fog.fogDensity;
	camera.options.post.fogHeight = lighting.fog.fogHeight;
	camera.options.post.fogFalloff = lighting.fog.fogFalloff;
	camera.sunDirection = scene.sunDirection;
	camera.sunColor = scene.sunColor;
	if (lighting.atmosphere && lighting.skybox.empty() && camera.Profile() == RenderProfile::Standard)
	{
		// Treat the authored sun as above-atmosphere irradiance. Surface lighting,
		// fog, the sky and baked captures all receive the attenuated spectrum.
		const float elevation = camera.sunDirection.y;
		const float day = std::clamp((elevation + .14f) / .2f, 0.f, 1.f);
		const float height = (std::max)(0.f, elevation);
		const float mass = .5f / sqrtf(.004f + height * height);
		const float3 molecular(.052f, .121f, .296f);
		for (int i = 0; i < 3; ++i)
		{
			const float extinction = molecular[i] + .022f * lighting.turbidity;
			camera.sunColor[i] *= day * day * (3 - 2 * day) * expf(-extinction * mass);
		}
	}
}

void SceneLighting::Apply(Graphics::ViewData& view, const Json* sky) const
{
	float angle = rotation;
	float4 color = ShaderValues::ToLinear(float4(tint, 1)) * exposure;
	if (sky)
	{
		angle += sky->at("rotation").get<float>();
		color = color.Mul(ShaderValues::ToLinear(float4(Color(sky->at("tint")), 1))) * sky->at("exposure").get<float>();
	}
	else color *= daylight;
	angle = math::DegToRad(angle);
	view.environment[0] = cosf(angle);
	view.environment[1] = sinf(angle);
	view.environment[2] = irradianceIntensity;
	view.environment[3] = specularIntensity;
	memcpy(view.environmentTint, color.ptr(), sizeof view.environmentTint);
}

float4 SceneLighting::SkyParameters(float time) const
{
	const float haze = atmosphere && skybox.empty() ? turbidity : 0;
	return float4(haze, clouds ? cloudCoverage : 0, time * cloudSpeed, math::DegToRad(rotation));
}

float4 SceneLighting::CloudLayer() const
{
	return float4(cloudHeight, clouds && volumetricClouds ? cloudDepth : 0.f,
		clouds ? cloudShadows : 0.f, atmosphere && skybox.empty() ? aerialPerspective : 0.f);
}

void SceneLighting::ApplyWorld(Graphics::ViewData& view, const Camera& camera) const
{
	const auto sky = SkyParameters(view.time[1]);
	memcpy(view.worldSky, sky.ptr(), sizeof view.worldSky);
	const auto layer = CloudLayer();
	memcpy(view.cloudLayer, layer.ptr(), sizeof view.cloudLayer);
	const bool linked = camera.sunDirection.LengthSq() > .5f;
	const float4 ray(camera.sunDirection, linked ? 1.f : 0.f);
	const float4 radiance(camera.sunColor, 0);
	memcpy(view.worldSun, ray.ptr(), sizeof view.worldSun);
	memcpy(view.worldRadiance, radiance.ptr(), sizeof view.worldRadiance);
	if (!camera.showFog || camera.options.debugView)
	{
		view.cloudLayer[3] = 0;
		return;
	}
	for (size_t i = 0; i < localFog.size(); ++i)
	{
		const auto& volume = localFog[i];
		auto& region = view.localFog[i];
		const float4 center(volume.center, volume.density);
		const float4 extents(volume.extents, volume.fade);
		const auto color = ShaderValues::ToLinear(float4(volume.color, 1));
		memcpy(region.centerDensity, center.ptr(), sizeof region.centerDensity);
		memcpy(region.extentsFade, extents.ptr(), sizeof region.extentsFade);
		memcpy(region.color, color.ptr(), sizeof region.color);
	}
	view.worldFog[0] = volumetricFog ? volumeDensity : 0;
	view.worldFog[1] = volumeDistance;
	view.worldFog[2] = lightShafts ? shaftStrength : 0;
	view.worldFog[3] = float(volumeSteps);
}
