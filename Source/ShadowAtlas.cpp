#define NOMINMAX
#include "ShadowAtlas.h"
#include "Renderer.h"
#include "ComponentLight.h"
#include "ComponentMeshRenderer.h"
#include "Material.h"

#include <algorithm>
#include <cmath>

namespace
{
	struct Allocation
	{
		const Graphics::LightData* light;
		const ShadowSettings* settings;
		float priority;
		int tiles;
	};

	std::vector<Allocation> Allocate(const Frustum& eye, const RenderScene& scene, int& count, int& size)
	{
		std::vector<Allocation> requests;
		for (const auto& request : scene.shadows)
		{
			auto source = std::ranges::find_if(scene.lights, [&](const auto& light)
			{
				return light.spot[3] == request.id;
			});
			if (source == scene.lights.end()) continue;
			auto type = LightType(int(source->spot[2]));
			float weight = source->color[0] + source->color[1] + source->color[2];
			int tiles = 3;
			if (type != LightType::Directional)
			{
				float3 origin(source->position[0], source->position[1], source->position[2]);
				float distance = eye.pos.Distance(origin);
				float range = source->color[3];
				if (distance > request.settings.distance + range) continue;
				weight /= std::max(1.f, distance * distance);
				tiles = type == LightType::Point ? 6 : 1;
			}
			else if (request.settings.distance <= eye.nearPlaneDistance) continue;
			requests.push_back({&*source, &request.settings, weight, tiles});
		}
		std::ranges::sort(requests, [](const auto& a, const auto& b)
		{
			if (a.priority != b.priority) return a.priority > b.priority;
			return a.light->spot[3] < b.light->spot[3];
		});
		// A point light is either allocated all six faces or left unshadowed.
		std::erase_if(requests, [&](const auto& request)
		{
			if (count + request.tiles > Graphics::shadowTiles) return true;
			count += request.tiles;
			size = std::max(size, request.settings->resolution);
			return false;
		});
		return requests;
	}

	void Orient(Frustum& lens, float3 direction)
	{
		lens.front = direction;
		const float3 up = std::abs(direction.y) > .95f ? float3::unitZ : float3::unitY;
		lens.up = direction.Cross(up).Cross(direction).Normalized();
	}

	void Cascade(Frustum& lens, const Frustum& eye, float nearZ, float farZ, int size, const AABB& casters)
	{
		lens.type = OrthographicFrustum;
		float dx = eye.orthographicWidth * .5f;
		float dy = eye.orthographicHeight * .5f;
		if (eye.type == PerspectiveFrustum)
		{
			dx = std::tan(eye.horizontalFov * .5f) * farZ;
			dy = std::tan(eye.verticalFov * .5f) * farZ;
		}
		const float dz = (farZ - nearZ) * .5f;
		float radius = std::sqrt(dx * dx + dy * dy + dz * dz);
		const float unit = (2 * radius) / (size - 4);
		auto center = eye.pos + eye.front * (nearZ + dz);
		for (const auto& axis : {lens.WorldRight(), lens.up})
		{
			float distance = center.Dot(axis);
			center += axis * (std::round(distance / unit) * unit - distance);
		}
		// Include off-screen casters along the light direction, without growing the XY footprint.
		float extent = (center - casters.CenterPoint()).Dot(lens.front) + casters.HalfSize().Length();
		float back = std::max(radius, extent) + 1;
		lens.pos = center - lens.front * back;
		lens.orthographicWidth = lens.orthographicHeight = unit * size;
		lens.nearPlaneDistance = .1f;
		lens.farPlaneDistance = back + radius + 1;
	}

	void Local(Frustum& lens, const Graphics::LightData& light, int face)
	{
		lens.type = PerspectiveFrustum;
		lens.pos = float3(light.position[0], light.position[1], light.position[2]);
		lens.farPlaneDistance = light.color[3];
		lens.nearPlaneDistance = std::min(.05f, lens.farPlaneDistance * .01f);
		if (int(light.spot[2]) == int(LightType::Point))
		{
			const float3 axes[] = {float3::unitX, -float3::unitX, float3::unitY, -float3::unitY, float3::unitZ, -float3::unitZ};
			Orient(lens, axes[face]);
			lens.horizontalFov = lens.verticalFov = math::DegToRad(90.f);
		}
		else
		{
			auto outer = std::clamp(-light.spot[1] / light.spot[0], 0.f, 1.f);
			lens.horizontalFov = lens.verticalFov = 2 * std::acos(outer);
		}
	}

	void DrawCasters(Camera& camera, int size, const RenderScene& scene, float* matrix)
	{
		std::vector<size_t> visible;
		Renderer::Cull(camera, scene.items, visible);
		auto shadow = Renderer::DescribeView(camera, float2(float(size), float(size)), {});
		memcpy(matrix, shadow.viewProjection, sizeof shadow.viewProjection);
		Graphics::SetView(shadow);
		static Material fallback("Opaque caster", Shader::shadow);
		for (auto index : visible)
		{
			const auto& item = scene.items[index];
			if (!item.component->castShadows) continue;
			auto material = item.component->GetSharedMaterial();
			if (material && material->Transparent()) continue;
			auto* shader = material ? material->GetShader() : nullptr;
			MaterialDraw caster;
			if (shader && shader->HasPass(ShaderPass::Shadow))
				caster = material->PreparePass(ShaderPass::Shadow, item.component->properties);
			else caster = fallback.Prepare();
			Graphics::DrawOptions options;
			options.state.cull = material ? material->State().cull : Graphics::CullMode::Back;
			options.mirrored = item.pose.Determinant3() < 0;
			auto object = Renderer::DescribeObject(item);
			Graphics::Draw(item.Geometry(), caster.program, options, caster.binding, &object);
		}
	}
}

void ShadowAtlas::Render(Camera& eye, const RenderScene& scene, Graphics::ViewData& view)
{
	if (scene.shadows.empty() || scene.items.empty()) return;
	int count = 0, stride = 0;
	auto requests = Allocate(eye.frustum, scene, count, stride);
	if (requests.empty()) return;
	int columns = int(std::ceil(std::sqrt(float(count))));
	int extent = columns * stride;
	if (!Graphics::BeginShadow(extent)) return;
	try
	{
		AABB bounds = scene.items.front().bounds;
		for (const auto& item : scene.items) bounds.Enclose(item.bounds);
		int tile = 0;
		for (const auto& request : requests)
		{
			const auto& settings = *request.settings;
			const auto& source = *request.light;
			int size = settings.resolution;
			Camera camera;
			camera.options.mask = settings.mask;
			// Surfaces can read the profile, so casters must match what the eye draws.
			camera.options.profile = eye.Profile();
			auto& lens = camera.frustum;
			Orient(lens, float3(source.direction[0], source.direction[1], source.direction[2]));
			float start = eye.frustum.nearPlaneDistance;
			float range = std::min(eye.frustum.farPlaneDistance, settings.distance) - start;
			float nearZ = start;
			for (int face = 0; face < request.tiles; ++face, ++tile)
			{
				int x = (tile % columns) * stride;
				int y = (tile / columns) * stride;
				float split = 0;
				if (source.position[3] == 0)
				{
					const float ends[] = {.1f, .35f, 1.f};
					split = start + range * ends[face];
					Cascade(lens, eye.frustum, nearZ, split, size, bounds);
					nearZ = std::max(start, split * .9f);
				}
				else Local(lens, source, face);
				Graphics::Viewport(x, extent - y - size, size, size, nullptr, false);
				DrawCasters(camera, size, scene, view.shadowVP[tile]);
				auto& params = view.shadowSettings[tile];
				params[0] = source.spot[3];
				params[1] = settings.bias;
				params[2] = settings.strength;
				params[3] = settings.normalBias;
				auto& rect = view.shadowRect[tile];
				rect[0] = float(x) / extent;
				rect[1] = float(y) / extent;
				rect[2] = float(size) / extent;
				rect[3] = split;
				auto& control = view.shadowControl[tile];
				control[0] = settings.filtered ? 1.f : 0.f;
				control[1] = settings.distance;
			}
		}
		view.shadow[0] = float(count);
		view.shadow[1] = 1.f / extent;
		view.shadow[2] = float(scene.shadows.size() - requests.size());
	}
	catch (...)
	{
		Graphics::EndShadow();
		throw;
	}
	Graphics::EndShadow();
}
