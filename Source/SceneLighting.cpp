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
}

SceneLighting::Json SceneLighting::Validate(const Json& values)
{
	Json result = {{"version", 1}, {"skybox", ""}, {"sun", ""}, {"followSun", true},
		{"daylight", 1.f}, {"rotation", 0.f}, {"exposure", 1.f}, {"tint", {1.f, 1.f, 1.f}},
		{"ambient", {.35f, .37f, .42f}}, {"irradianceIntensity", .65f}, {"specularIntensity", 1.f},
		{"fogDensity", 0.f}, {"fogHeight", 0.f}, {"fogFalloff", .1f}, {"fogColor", {.7f, .78f, .87f}}};
	if (!values.is_object()) throw std::runtime_error("Expected a Lighting asset.");
	for (const auto& [key, value] : values.items())
	{
		if (!result.contains(key)) throw std::runtime_error("Unknown lighting setting " + key);
		const auto& expected = result.at(key);
		bool valid = false;
		if (key == "version") valid = value.is_number_integer() && value == 1;
		else if (expected.is_boolean()) valid = value.is_boolean();
		else if (expected.is_string())
		{
			valid = value.is_string() && value.get_ref<const std::string&>().find_first_of("/\\\r\n") == std::string::npos;
		}
		else if (expected.is_array())
		{
			valid = value.is_array() && value.size() == 3;
			for (const auto& v : value) valid = valid && v.is_number() && v >= 0 && v <= 1;
		}
		else if (value.is_number())
		{
			const float v = value.get<float>();
			if (key == "fogHeight" || key == "rotation") valid = std::abs(v) <= 1e6f;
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
