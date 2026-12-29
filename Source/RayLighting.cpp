#define NOMINMAX
#include "RayLighting.h"
#include "ComponentMeshRenderer.h"
#include "GameObject.h"
#include "ModuleResources.h"
#include "Renderer.h"
#include "ResourceTexture.h"
#include "SceneLighting.h"
#include "TextureImporter.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

RayHistory::~RayHistory()
{
	for (auto handle : output) Graphics::Destroy(handle);
}

namespace
{
	template<class T>
	T Property(ComponentMeshRenderer& renderer, Material& material, const std::string& key, T fallback)
	{
		auto& values = renderer.properties.values;
		auto it = values.find(key);
		if (it != values.end())
		{
			if (auto* value = std::get_if<T>(&it->second)) return *value;
		}
		if (auto field = material.Get(key))
		{
			if (auto* value = std::get_if<T>(&*field)) return *value;
		}
		return fallback;
	}

	void DescribeMap(Graphics::RayMap& map, Graphics::Handle& handle, ComponentMeshRenderer& renderer, Material& material,
		const std::string& field, const float4& color)
	{
		memcpy(map.color, color.ptr(), sizeof map.color);
		if (color.x == 0 && color.y == 0 && color.z == 0 && field == "emissionMap") return;
		auto id = Property(renderer, material, field, TextureReference{}).id;
		if (id.empty() || id == "white") return;
		if (id == "black" || id == "gray")
		{
			for (int i = 0; i < 3; ++i) map.color[i] *= id == "gray" ? .21586f : 0;
			return;
		}
		auto* texture = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
		if (!texture || !texture->texture || !texture->texture->lightingScale) return;
		handle = texture->texture->texture.id;
		const std::string prefix = field == "albedo" ? "uv" : field;
		const auto uv = Property(renderer, material, prefix + "Transform", float4(1, 1, 0, 0));
		memcpy(map.uv, uv.ptr(), sizeof map.uv);
		map.parameters[1] = Property(renderer, material, prefix + "Rotation", 0.f);
		const bool secondary = Property(renderer, material, field + "UV", 0.f) > .5f;
		map.parameters[2] = float(unsigned(secondary) | (unsigned(texture->sampling.wrapU) << 1) |
			(unsigned(texture->sampling.wrapV) << 3));
		map.parameters[3] = texture->linear ? 1.f : 2.f;
		static_assert(sizeof map.texels == sizeof texture->texture->lighting);
		memcpy(map.texels, texture->texture->lighting.data(), sizeof map.texels);
		for (int i = 0; i < 3; ++i) map.color[i] *= texture->texture->lightingScale;
	}

	void DescribeMaterial(Graphics::RayInstance& item, ComponentMeshRenderer& renderer, Material& material, bool indirect)
	{
		const auto tint = ShaderValues::ToLinear(Property(renderer, material, "color", float4(1, 1, 1, 1)));
		DescribeMap(item.albedo, item.textures[0], renderer, material, "albedo", tint);
		item.albedo.parameters[0] = Property(renderer, material, "cutoff", 0.f);
		if (indirect)
		{
			const auto emission = ShaderValues::ToLinear(Property(renderer, material, "emission", float4(0, 0, 0, 1)));
			DescribeMap(item.emission, item.textures[1], renderer, material, "emissionMap", emission);
			const float metal = Property(renderer, material, "metallic", 0.f);
			const float roughness = Property(renderer, material, "roughness", .5f);
			DescribeMap(item.factors, item.textures[2], renderer, material, "metallicRoughness", float4(1, roughness, metal, 1));
			item.factors.parameters[0] = Property(renderer, material, "ior", 1.5f);
		}
	}

	template<class T>
	void IncludeInHistory(uint64_t& signature, const T& value)
	{
		const std::string_view bytes(reinterpret_cast<const char*>(&value), sizeof value);
		signature ^= std::hash<std::string_view>{}(bytes);
		signature *= 1099511628211ull;
	}

	void SelectLights(const Camera& camera, const RenderScene& scene, Graphics::ViewData& view,
		Graphics::RayParameters& params, uint32_t* masks)
	{
		struct Candidate
		{
			const Graphics::LightData* light;
			const ShadowSettings* shadow;
			float score;
		};
		std::vector<Candidate> lights;
		for (const auto& light : scene.lights)
		{
			const uint32_t id = uint32_t(light.spot[3]);
			const auto shadow = std::ranges::find(scene.shadows, id, &ShadowRequest::id);
			const ShadowSettings* settings = shadow == scene.shadows.end() ? nullptr : &shadow->settings;
			const float3 position(light.position[0], light.position[1], light.position[2]);
			const float distance = light.position[3] ? camera.frustum.pos.DistanceSq(position) : 0;
			float score = (light.color[0] + light.color[1] + light.color[2]) / (1 + distance);
			if (id && id == view.lightCount[1]) score = 1e30f;
			lights.push_back({&light, settings, score});
		}
		std::ranges::stable_sort(lights, [](const Candidate& a, const Candidate& b)
		{
			if (bool(a.shadow) != bool(b.shadow)) return a.shadow != nullptr;
			return a.score > b.score;
		});
		// Primary visibility has four channels. Secondary hits evaluate the larger
		// light list at the hit position, including lights outside the camera frustum.
		params.lightCount = uint32_t(std::min<size_t>(Graphics::maxLights, lights.size()));
		params.sunIndex = Graphics::maxLights;
		for (uint32_t i = 0; i < params.lightCount; ++i)
		{
			auto& candidate = lights[i];
			const auto* shadow = candidate.shadow;
			params.lights[i] = *candidate.light;
			const uint32_t id = uint32_t(candidate.light->spot[3]);
			if (id && id == view.lightCount[1])
			{
				params.sunIndex = i;
				if (view.worldSky[0] > 0) std::copy_n(view.worldRadiance, 3, params.lights[i].color);
			}
			if (!shadow) continue;
			if (i < 4)
			{
				if (camera.environment->rayShadows) view.rayLights[i] = id;
				masks[i] = uint32_t(shadow->mask);
				params.settings[i][3] = float(view.rayLights[i] != 0);
			}
			else
			{
				// Reuse a caster mask only if it represents exactly the same layers.
				auto* match = std::find(masks, masks + 4, uint32_t(shadow->mask));
				if (match == masks + 4) continue;
				params.settings[i][3] = float(match - masks);
			}
			params.settings[i][0] = shadow->strength;
			params.settings[i][1] = shadow->distance;
			params.settings[i][2] = std::max(.0005f, shadow->normalBias);
		}
	}
}

bool RayLighting::Requested(const Camera& camera)
{
	const auto& lighting = camera.environment;
	return lighting && !camera.captureReflection && !camera.options.debugView && camera.drawMode == DrawMode::Shaded &&
		(lighting->rayShadows || lighting->rayGI || lighting->rayReflections) && Graphics::RayQueriesSupported();
}

Graphics::Handle RayLighting::Render(Camera& camera, const RenderScene& scene, Graphics::ViewData& view, Graphics::Handle depth)
{
	if (!depth) return 0;
	auto& lighting = *camera.environment;
	Graphics::RayParameters params{};
	auto inverse = float4x4::identity;
	memcpy(inverse.ptr(), view.viewProjection, sizeof params.inverse);
	if (!inverse.Inverse()) return 0;
	memcpy(params.inverse, inverse.ptr(), sizeof params.inverse);
	memcpy(params.camera, view.cameraPosition, sizeof params.camera);
	memcpy(params.ambient, view.ambient, sizeof params.ambient);
	memcpy(params.forward, camera.frustum.front.ptr(), 3 * sizeof(float));
	params.forward[3] = camera.frustum.type == OrthographicFrustum ? 1.f : 0.f;
	const int step = lighting.rayHalfResolution ? 2 : 1;
	params.width = (uint32_t(view.screen[0]) + step - 1) / step;
	params.height = (uint32_t(view.screen[1]) + step - 1) / step;
	params.distance = lighting.rayDistance;
	params.sunRadius = tanf(lighting.raySunAngle * .00872664626f);
	params.samples = lighting.raySamples;
	params.flags = (lighting.rayGI ? 1u : 0u) | (lighting.rayReflections ? 2u : 0u);
	uint32_t masks[4]{};
	SelectLights(camera, scene, view, params, masks);
	std::copy_n(view.worldSky, 4, params.worldSky);
	std::copy_n(view.cloudLayer, 4, params.cloudLayer);
	if (!params.flags && !view.rayLights[0]) return 0;

	uint64_t signature = 14695981039346656037ull;
	IncludeInHistory(signature, params.lights);
	IncludeInHistory(signature, params.settings);
	IncludeInHistory(signature, params.ambient);
	IncludeInHistory(signature, params.distance);
	IncludeInHistory(signature, params.sunRadius);
	IncludeInHistory(signature, params.samples);
	IncludeInHistory(signature, masks);
	IncludeInHistory(signature, params.cloudLayer);
	std::vector<Graphics::RayInstance> instances;
	instances.reserve(scene.items.size());
	std::unordered_map<Material*, size_t> materials;
	for (const auto& item : scene.items)
	{
		auto& renderer = *item.component;
		auto material = renderer.GetSharedMaterial();
		if (!material || material->Transparent() || material->ShaderId() == Shader::decal) continue;
		const uint32_t layer = 1u << renderer.owner->layer;
		uint32_t mask = (layer & uint32_t(camera.options.mask)) && params.flags ? 16u : 0u;
		if (renderer.castShadows)
		{
			for (int i = 0; i < 4; ++i)
				if (layer & masks[i]) mask |= 1u << i;
		}
		if (!mask || !item.pose.IsFinite() || fabsf(item.pose.Determinant3()) < 1e-12f) continue;
		auto geometry = item.Geometry();
		if (!geometry) continue;
		auto& instance = instances.emplace_back();
		instance.mesh = geometry;
		instance.mask = mask;
		memcpy(instance.transform, item.pose.Transposed().ptr(), sizeof instance.transform);
		IncludeInHistory(signature, instance.mask);
		if (renderer.properties.values.empty() && renderer.properties.textures.empty())
		{
			auto [it, inserted] = materials.try_emplace(material.get(), instances.size() - 1);
			if (!inserted)
			{
				const auto& shared = instances[it->second];
				std::copy_n(shared.textures, 3, instance.textures);
				instance.albedo = shared.albedo;
				instance.emission = shared.emission;
				instance.factors = shared.factors;
				continue;
			}
		}
		DescribeMaterial(instance, renderer, *material, params.flags != 0);
		IncludeInHistory(signature, instance.textures);
		IncludeInHistory(signature, instance.albedo);
		IncludeInHistory(signature, instance.emission);
		IncludeInHistory(signature, instance.factors);
	}
	if (instances.empty()) return 0;
	if (!camera.rayHistory) camera.rayHistory = std::make_shared<RayHistory>();
	auto& history = *camera.rayHistory;
	const uint64_t frame = Graphics::FrameCount() + 1;
	params.frame = uint32_t(frame);
	params.history = history.lastFrame && frame == history.lastFrame + 1 && history.modes == params.flags &&
		history.width == params.width && history.height == params.height &&
		history.lightingSignature == signature;
	memcpy(params.previous, history.previous, sizeof params.previous);
	params.jitterDelta[0] = history.jitter[0] - camera.jitter.x;
	params.jitterDelta[1] = history.jitter[1] - camera.jitter.y;
	auto output = Graphics::TraceLighting(depth, instances, params, history);
	if (!output) return 0;
	history.lastFrame = frame;
	history.jitter[0] = camera.jitter.x;
	history.jitter[1] = camera.jitter.y;
	history.modes = params.flags;
	memcpy(history.previous, view.viewProjection, sizeof history.previous);
	history.lightingSignature = signature;
	view.raySettings[0] = float(params.width);
	view.raySettings[1] = float(params.height);
	view.raySettings[2] = lighting.rayGI ? lighting.giStrength : 0;
	view.raySettings[3] = lighting.rayReflections ? 1.f : 0.f;
	return output;
}
