#define NOMINMAX
#include "ShadowAtlas.h"
#include "GraphicsDepth.h"
#include "Renderer.h"
#include "ComponentLight.h"
#include "ComponentMeshRenderer.h"
#include "Material.h"
#include "PassMaterials.h"
#include "GameTime.h"
#include "MathGeoLib/include/Geometry/Plane.h"

#include <algorithm>
#include <array>
#include <cmath>

struct ShadowHistory
{
	struct Resident
	{
		uint32_t id;
		float fade;
	};

	struct TileState
	{
		std::string key;
		bool valid = false;
	};
	struct Cache
	{
		uint64_t revision = 0;
		int extent = 0;
		TileState tiles[Graphics::shadowTiles];
	};
	Cache cache[Graphics::framesInFlight];
	std::vector<Resident> active;
	uint64_t frame = 0;
	float time = 0;
	float3 position = float3::zero;
	float3 front = float3::zero;
};

namespace
{
	struct Allocation
	{
		const Graphics::LightData* light;
		ShadowSettings settings;
		float priority;
		int tiles;
		bool visibleReceiver = true;
		bool selected = false;
		int previous = -1;
		float fade = 1;
	};

	struct Tile
	{
		int x, y, size;
	};

	using Layout = std::array<Tile, Graphics::shadowTiles>;

	// Place the largest squares first. The shader still sees a contiguous range
	// per light, even when a small face fills a gap between cascade tiles.
	int Pack(std::span<const Allocation> requests, Layout& layout)
	{
		std::array<int, Graphics::shadowTiles> indices{};
		int count = 0;
		int area = 0;
		for (const Allocation& request : requests)
		{
			for (int face = 0; face < request.tiles; ++face)
			{
				const int size = request.settings.resolution;
				area += size * size;
				layout[count].size = size;
				indices[count] = count;
				++count;
			}
		}
		std::stable_sort(indices.begin(), indices.begin() + count, [&](int a, int b)
		{
			return layout[a].size > layout[b].size;
		});
		const int largest = layout[indices[0]].size;
		const int smallest = layout[indices[count - 1]].size;
		for (int extent = largest;; extent += smallest)
		{
			if (extent * extent < area)
				continue;
			int placed = 0;
			while (placed < count)
			{
				Tile& tile = layout[indices[placed]];
				bool free = false;
				for (int y = 0; y + tile.size <= extent && !free; y += tile.size)
				{
					for (int x = 0; x + tile.size <= extent; x += tile.size)
					{
						free = std::none_of(indices.begin(), indices.begin() + placed, [&](int index)
						{
							const Tile& other = layout[index];
							return x < other.x + other.size && x + tile.size > other.x && y < other.y + other.size && y + tile.size > other.y;
						});
						if (!free)
							continue;
						tile.x = x;
						tile.y = y;
						break;
					}
				}
				if (!free)
					break;
				++placed;
			}
			if (placed == count)
				return extent;
		}
	}

	// Conservative support of a finite cone or sphere along the inward plane normal.
	// A light behind the camera can still reach receivers inside the frustum.
	bool ReachesView(const Graphics::LightData& light, const float3& origin, const Plane (&planes)[6])
	{
		const float range = light.color[3];
		const float3 direction(light.direction[0], light.direction[1], light.direction[2]);
		const bool spot = int(light.spot[2]) == int(LightType::Spot) && light.spot[0] > 0;
		const float cosine = spot ? std::clamp(-light.spot[1] / light.spot[0], 0.f, 1.f) : 0;
		for (const Plane& plane : planes)
		{
			const float distance = plane.SignedDistance(origin);
			if (distance <= 0)
				continue;
			if (distance > range)
				return false;
			if (!spot)
				continue;
			const float facing = -plane.normal.Dot(direction);
			if (facing >= cosine)
				continue;
			const float sineProduct = std::sqrt(std::max(0.f, (1 - facing * facing) * (1 - cosine * cosine)));
			if (distance > range * (facing * cosine + sineProduct))
				return false;
		}
		return true;
	}

	std::vector<Allocation> Allocate(Camera& camera, const RenderScene& scene, std::span<const size_t> visible, uint32_t sun)
	{
		const CameraLens& eye = camera.frustum;
		const StandardQuality quality = camera.Quality();
		Plane planes[6];
		camera.CullingPlanes(planes);
		std::vector<Allocation> requests;
		int demand = 0;
		for (const ShadowRequest& request : scene.shadows)
		{
			std::vector<Graphics::LightData>::const_iterator source = std::ranges::find_if(scene.lights, [&](const Graphics::LightData& light)
			{
				return light.spot[3] == request.id;
			});
			if (source == scene.lights.end())
				continue;
			ShadowSettings settings = request.settings;
			if (quality.shadowResolution > 0)
				settings.resolution = std::min(settings.resolution, quality.shadowResolution);
			if (quality.shadowDistance > 0)
				settings.distance = std::min(settings.distance, quality.shadowDistance);
			if (settings.distance <= eye.nearPlaneDistance || settings.resolution <= 4)
				continue;
			LightType type = LightType(int(source->spot[2]));
			float weight = (source->color[0] + source->color[1] + source->color[2]) * settings.strength;
			if (weight <= 0)
				continue;
			int tiles = 3;
			if (type != LightType::Directional)
			{
				float3 origin(source->position[0], source->position[1], source->position[2]);
				if ((origin - eye.pos).Dot(eye.front) > settings.distance + source->color[3])
					continue;
				if (!ReachesView(*source, origin, planes))
					continue;
				weight /= std::max(1.f, eye.pos.DistanceSq(origin));
				tiles = type == LightType::Spot ? 1 : 6;
			}
			demand += tiles;
			requests.push_back({&*source, settings, weight, tiles});
		}
		// Avoid scanning the visible set in the common case when every light fits.
		// Rank receivers only. The caster draw must still include offscreen geometry.
		if (demand > Graphics::shadowTiles)
		{
			for (Allocation& request : requests)
			{
				const Graphics::LightData& light = *request.light;
				const float3 origin(light.position[0], light.position[1], light.position[2]);
				const float3 axis(light.direction[0], light.direction[1], light.direction[2]);
				const float range = light.color[3];
				const bool spot = request.tiles == 1 && light.spot[0] > 0;
				const float cosine = spot ? std::clamp(-light.spot[1] / light.spot[0], 0.f, 1.f) : 0;
				const float sine = std::sqrt(1 - cosine * cosine);
				request.visibleReceiver = std::ranges::any_of(visible, [&](size_t index)
				{
					const RenderItem& item = scene.items[index];
					if (!item.component->receiveShadows)
						return false;
					if (item.boundsPadding < 0)
						return true;
					const float3 center = item.bounds.CenterPoint();
					const float radius = item.bounds.HalfSize().Length();
					if ((center - eye.pos).Dot(eye.front) > request.settings.distance + radius)
						return false;
					if (light.position[3] == 0)
						return true;
					if (item.bounds.ClosestPoint(origin).DistanceSq(origin) > range * range)
						return false;
					if (!spot)
						return true;
					// A bright spot pointing away must not displace a light aimed at the receiver.
					const float3 delta = center - origin;
					const float axial = delta.Dot(axis);
					if (axial < -radius)
						return false;
					const float radial = std::sqrt(std::max(0.f, delta.LengthSq() - axial * axial));
					return radial * cosine - axial * sine <= radius;
				});
			}
		}
		if (requests.empty())
		{
			camera.shadowHistory.reset();
			return {};
		}
		if (!camera.shadowHistory)
			camera.shadowHistory = std::make_shared<ShadowHistory>();
		ShadowHistory& history = *camera.shadowHistory;
		const uint64_t frame = Graphics::FrameCount();
		const float time = GameTime::RenderTime();
		const bool cut = frame > history.frame + 1 || frame < history.frame || eye.front.Dot(history.front) < .7071f ||
			eye.pos.DistanceSq(history.position) > 25.f;
		if (cut)
			history.active.clear();
		for (Allocation& request : requests)
		{
			for (int i = 0; i < int(history.active.size()); ++i)
			{
				const ShadowHistory::Resident& resident = history.active[i];
				if (resident.id != request.light->spot[3])
					continue;
				request.previous = i;
				request.fade = resident.fade;
				// Keep near-tied lights resident as the camera moves across their midpoint.
				request.priority *= 1.15f;
				break;
			}
		}
		std::ranges::sort(requests, [sun](const Allocation& a, const Allocation& b)
		{
			if (a.visibleReceiver != b.visibleReceiver)
				return a.visibleReceiver;
			if (sun && (a.light->spot[3] == sun) != (b.light->spot[3] == sun))
				return a.light->spot[3] == sun;
			if ((a.tiles == 3) != (b.tiles == 3))
				return a.tiles == 3;
			if (a.priority != b.priority)
				return a.priority > b.priority;
			return a.light->spot[3] < b.light->spot[3];
		});
		// Select whole point lights and cascade sets. Retire a visible loser over
		// 100 ms before handing its space to a newcomer. Never exceed the budget.
		int wanted = 0;
		for (Allocation& request : requests)
		{
			if (wanted + request.tiles > Graphics::shadowTiles)
				continue;
			request.selected = true;
			wanted += request.tiles;
		}
		const float step = frame == history.frame ? 0.f : std::clamp((time - history.time) * 10.f, .04f, 1.f);
		std::ranges::stable_sort(requests, [](const Allocation& a, const Allocation& b)
		{
			if (a.previous < 0 || b.previous < 0)
				return a.previous > b.previous;
			return a.previous < b.previous;
		});
		const bool first = history.active.empty();
		history.active.clear();
		int count = 0;
		size_t kept = 0;
		for (Allocation& request : requests)
		{
			if (count + request.tiles > Graphics::shadowTiles)
				continue;
			if (!request.selected && (request.previous < 0 || !request.visibleReceiver))
				continue;
			if (request.previous < 0 && !first)
				request.fade = 0;
			request.fade = std::clamp(request.fade + (request.selected ? step : -step), 0.f, 1.f);
			if (!request.selected && request.fade <= 0)
				continue;
			count += request.tiles;
			request.settings.strength *= request.fade;
			history.active.push_back({uint32_t(request.light->spot[3]), request.fade});
			requests[kept++] = request;
		}
		requests.resize(kept);
		history.frame = frame;
		history.time = time;
		history.position = eye.pos;
		history.front = eye.front;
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
		float3 center = eye.pos + eye.front * (nearZ + dz);
		for (const float3& axis : {lens.WorldRight(), lens.up})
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
		if (int(light.spot[2]) != int(LightType::Spot))
		{
			const float3 axes[] = {float3::unitX, -float3::unitX, float3::unitY, -float3::unitY, float3::unitZ, -float3::unitZ};
			Orient(lens, axes[face]);
			lens.horizontalFov = lens.verticalFov = math::DegToRad(90.f);
		}
		else
		{
			float outer = std::clamp(-light.spot[1] / light.spot[0], 0.f, 1.f);
			lens.horizontalFov = lens.verticalFov = 2 * std::acos(outer);
		}
	}

	bool StaticCasters(const RenderScene& scene, const std::vector<size_t>& visible, const Tile& tile, const Graphics::ViewData& shadow,
		ShadowHistory::TileState& state)
	{
		// Exact keys avoid stale shadows after a light move, repack, layer or LOD change.
		// Re-evaluate the entire tile for arbitrary vertex/coverage code or streamed geometry.
		bool valid = std::exchange(state.valid, false);
		CoverageKey key;
		key.bytes.reserve(state.key.size());
		key.Write(tile.x);
		key.Write(tile.y);
		key.Write(tile.size);
		key.Write(shadow.viewProjection);
		for (uint64_t index : visible)
		{
			const RenderItem& item = scene.items[index];
			if (!item.component->castShadows)
				continue;
			std::shared_ptr<Material> material = item.component->GetSharedMaterial();
			if (material && (material->Transparent() || material->HasFeature(ShaderFeature::Decal)))
				continue;
			if (item.visualPose || item.component->skinIndex >= 0 || item.boundsPadding != 0)
				return false;
			Shader* shader = material ? material->GetShader() : nullptr;
			const bool custom = shader && shader->HasPass(ShaderPass::Shadow);
			key.Write(custom);
			if (custom && !key.Append(*material, item.component->properties, ShaderPass::Shadow))
				return false;
			key.Write(item.Geometry());
			key.bytes.append(reinterpret_cast<const char*>(item.pose.ptr()), 16 * sizeof(float));
			key.Write(material ? material->State().cull : Graphics::CullMode::Back);
		}
		state.valid = true;
		if (valid && key.bytes == state.key)
			return true;
		state.key.swap(key.bytes);
		return false;
	}

	void DrawCasters(Camera& camera, const Tile& tile, int extent, const RenderScene& scene, float* matrix, ShadowHistory::TileState* cache)
	{
		std::vector<size_t> visible;
		Renderer::Cull(camera, scene.items, visible);
		Graphics::ViewData shadow = Renderer::DescribeView(camera, float2(float(tile.size), float(tile.size)), {});
		memcpy(matrix, shadow.viewProjection, sizeof shadow.viewProjection);
		if (cache && StaticCasters(scene, visible, tile, shadow, *cache))
			return;
		Graphics::Viewport(tile.x, extent - tile.y - tile.size, tile.size, tile.size, nullptr, cache != nullptr);
		Graphics::SetView(shadow);
		static Material fallback("Opaque caster", Shader::shadow);
		PassMaterials casters(ShaderPass::Shadow);
		for (uint64_t index : visible)
		{
			const RenderItem& item = scene.items[index];
			if (!item.component->castShadows)
				continue;
			std::shared_ptr<Material> material = item.component->GetSharedMaterial();
			if (material && (material->Transparent() || material->HasFeature(ShaderFeature::Decal)))
				continue;
			Shader* shader = material ? material->GetShader() : nullptr;
			MaterialDraw caster;
			if (shader && shader->HasPass(ShaderPass::Shadow))
				caster = casters.Prepare(*material, item.component->properties);
			else
				caster = fallback.Prepare();
			Graphics::DrawOptions options;
			options.state.cull = material ? material->State().cull : Graphics::CullMode::Back;
			options.mirrored = item.pose.Determinant3() < 0;
			Graphics::ObjectData object = Renderer::DescribeObject(item);
			Graphics::Draw(item.Geometry(), caster.program, options, caster.binding, &object);
		}
	}
}

void ShadowAtlas::Render(Camera& eye, const RenderScene& scene, std::span<const size_t> visible, Graphics::ViewData& view)
{
	if (scene.shadows.empty() || scene.items.empty())
	{
		eye.shadowHistory.reset();
		return;
	}
	std::vector<Allocation> requests = Allocate(eye, scene, visible, view.lightCount[1]);
	if (requests.empty())
		return;
	Layout layout{};
	int extent = Pack(requests, layout);
	const bool caching = eye.Pipeline() != GraphicsPipeline::Polyx && eye.Quality().cacheShadows;
	ShadowHistory::Cache& cache = eye.shadowHistory->cache[Graphics::FrameSlot()];
	auto reusable = [&]()
	{
		return caching && cache.extent == extent && cache.revision && cache.revision == Graphics::ShadowRevision();
	};
	if (!reusable())
		cache = {};
	while (!Graphics::BeginShadow(extent, reusable()))
	{
		int largest = 0;
		for (const Allocation& request : requests)
			largest = std::max(largest, request.settings.resolution);
		if (largest <= 128)
			return;
		for (Allocation& request : requests)
			if (request.settings.resolution == largest)
				request.settings.resolution /= 2;
		extent = Pack(requests, layout);
	}
	try
	{
		AABB bounds = scene.items.front().bounds;
		for (const RenderItem& item : scene.items)
			bounds.Enclose(item.bounds);
		int tile = 0;
		for (const Allocation& request : requests)
		{
			const ShadowSettings& settings = request.settings;
			const Graphics::LightData& source = *request.light;
			int size = settings.resolution;
			Camera camera;
			camera.options.mask = settings.mask;
			camera.sceneView = eye.sceneView;
			CameraLens& lens = camera.frustum;
			Orient(lens, float3(source.direction[0], source.direction[1], source.direction[2]));
			float start = eye.frustum.nearPlaneDistance;
			float range = std::min(eye.frustum.farPlaneDistance, settings.distance) - start;
			float nearZ = start;
			for (int face = 0; face < request.tiles; ++face, ++tile)
			{
				const int x = layout[tile].x;
				const int y = layout[tile].y;
				float split = 0;
				if (source.position[3] == 0)
				{
					const float ends[] = {.1f, .35f, 1.f};
					split = start + range * ends[face];
					Cascade(lens, eye.frustum, nearZ, split, size, bounds);
					nearZ = std::max(start, split * .9f);
				}
				else
					Local(lens, source, face);
				DrawCasters(camera, layout[tile], extent, scene, view.shadowVP[tile], caching ? &cache.tiles[tile] : nullptr);
				float (&params)[4] = view.shadowSettings[tile];
				params[0] = source.spot[3];
				params[1] = settings.bias;
				params[2] = settings.strength;
				params[3] = settings.normalBias;
				float (&rect)[4] = view.shadowRect[tile];
				rect[0] = float(x) / extent;
				rect[1] = float(y) / extent;
				rect[2] = float(size) / extent;
				rect[3] = split;
				float (&control)[4] = view.shadowControl[tile];
				control[0] = settings.filtered ? 1.f : 0.f;
				control[1] = settings.distance;
				control[2] = lens.nearPlaneDistance;
				control[3] = lens.farPlaneDistance;
			}
		}
		if (caching)
		{
			for (int i = tile; i < Graphics::shadowTiles; ++i)
				cache.tiles[i].valid = false;
			cache.extent = extent;
			cache.revision = Graphics::ShadowRevision();
		}
		view.shadow[0] = float(tile);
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
