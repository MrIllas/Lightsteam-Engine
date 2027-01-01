#define NOMINMAX
#include "DynamicIrradiance.h"
#include "PlayerAPI.h"
#include "ComponentMeshRenderer.h"
#include "GameObject.h"
#include "ModuleResources.h"
#include "Renderer.h"
#include "ResourceMesh.h"
#include "ResourceTexture.h"
#include "SceneLighting.h"
#include "TextureImporter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <numeric>
#include <span>
#include <unordered_map>

namespace
{
	// Match the HLSL intrinsics used by the shared cloud-shadow calculation.
	namespace Clouds
	{
		using std::cos;
		using std::exp;
		using std::floor;
		using std::lerp;
		using std::max;
		using std::sin;

		float frac(float x)
		{
			return x - floor(x);
		}

		float saturate(float x)
		{
			return std::clamp(x, 0.f, 1.f);
		}

		float smoothstep(float start, float end, float x)
		{
			float t = saturate((x - start) / (end - start));
			return t * t * (3 - 2 * t);
		}

		float3 normalize(float3 direction)
		{
			return direction.Normalized();
		}

#include "../Resources/Packages/Rendering/ShaderLibrary/CloudTransmission.hlsli"
	}

	float3 ReadVector(const float* v)
	{
		return float3(v[0], v[1], v[2]);
	}

	struct SurfaceMap
	{
		const ResourceTexture* texture = nullptr;
		float4 constant = float4(1, 1, 1, 1);
		float4 transform = float4(1, 1, 0, 0);
		float sine = 0, cosine = 1;
		bool secondary = false;

		bool Matches(const SurfaceMap& other) const
		{
			return texture == other.texture && constant.Equals(other.constant) && transform.Equals(other.transform) && sine == other.sine &&
				cosine == other.cosine && secondary == other.secondary;
		}

		void Resolve(ComponentMeshRenderer& renderer, Material& material, const std::string& map)
		{
			std::string id = renderer.Property(&material, map, TextureReference{}).id;
			if (id.empty() || id == "white")
				return;
			if (id == "black")
				constant = float4(0, 0, 0, 1);
			else if (id == "gray")
				constant = float4(.21586f, .21586f, .21586f, 1);
			else
			{
				texture = ResourceProperties::Instance()->Find<ResourceTexture>(id.c_str());
				if (!texture || !texture->texture || !texture->texture->lightingScale)
				{
					texture = nullptr;
					return;
				}
				std::string prefix = map == "albedo" ? "uv" : map;
				transform = renderer.Property(&material, prefix + "Transform", transform);
				const float angle = renderer.Property(&material, prefix + "Rotation", 0.f);
				sine = sinf(angle);
				cosine = cosf(angle);
				secondary = renderer.Property(&material, map + "UV", 0.f) > .5f;
			}
		}

		static int Index(float t, TextureWrap wrap)
		{
			if (!std::isfinite(t))
				return 0;
			if (wrap == TextureWrap::Repeat)
				t -= floorf(t);
			if (wrap == TextureWrap::Mirror)
				t = 1 - fabsf(1 - (t - 2 * floorf(.5f * t)));
			constexpr int extent = TextureData::sampleSide;
			return std::min(int(std::clamp(t, 0.f, 1.f) * extent), extent - 1);
		}

		float4 Read(float2 first, float2 second) const
		{
			if (!texture)
				return constant;
			float2 uv = secondary ? second : first;
			float u = uv.x * transform.x;
			float v = uv.y * transform.y;
			int x = Index(u * cosine - v * sine + transform.z, texture->sampling.wrapU);
			int y = Index(u * sine + v * cosine + transform.w, texture->sampling.wrapV);
			const TextureData& textureData = *texture->texture;
			const unsigned char* texel = textureData.lighting.data() + (y * TextureData::sampleSide + x) * 4;
			float4 value = float4(texel[0], texel[1], texel[2], texel[3]) * (1.f / 255);
			if (!texture->linear)
				value = ShaderValues::ToLinear(value);
			return float4(value.xyz() * textureData.lightingScale, value.w);
		}
	};

	struct Surface
	{
		float4 color;
		float3 emission;
		float metallic;
		float cutoff;
		bool painted;
		SurfaceMap albedo, glow, metal;

		Surface(ComponentMeshRenderer& renderer, Material& material)
		{
			color = ShaderValues::ToLinear(renderer.Property(&material, "color", float4(1, 1, 1, 1)));
			emission = ShaderValues::ToLinear(renderer.Property(&material, "emission", float4(0, 0, 0, 1))).xyz();
			metallic = std::clamp(renderer.Property(&material, "metallic", 0.f), 0.f, 1.f);
			cutoff = renderer.Property(&material, "cutoff", 0.f);
			painted = renderer.UsesVertexColor(&material);
			albedo.Resolve(renderer, material, "albedo");
			if (emission.MaxElement() > 0)
				glow.Resolve(renderer, material, "emissionMap");
			if (metallic > 0)
				metal.Resolve(renderer, material, "metallicRoughness");
		}

		bool Matches(const Surface& other) const
		{
			return color.Equals(other.color) && emission.Equals(other.emission) && metallic == other.metallic && cutoff == other.cutoff &&
				painted == other.painted && albedo.Matches(other.albedo) && glow.Matches(other.glow) && metal.Matches(other.metal);
		}
	};

	struct Beam
	{
		float3 origin, direction, inverse;
		Beam(float3 start, float3 axis) : origin(start), direction(axis)
		{
			for (int i = 0; i < 3; ++i)
				inverse[i] = fabsf(axis[i]) < 1e-20f ? 1e20f : 1 / axis[i];
		}

		bool Reaches(const AABB& box, float exitDistance) const
		{
			float entryDistance = 0;
			for (int axis = 0; axis < 3; ++axis)
			{
				float a = (box.minPoint[axis] - origin[axis]) * inverse[axis];
				float b = (box.maxPoint[axis] - origin[axis]) * inverse[axis];
				entryDistance = std::max(entryDistance, std::min(a, b));
				exitDistance = std::min(exitDistance, std::max(a, b));
				if (entryDistance > exitDistance)
					return false;
			}
			return true;
		}
	};

	struct Hit
	{
		float distance;
		float3 normal = float3::zero;
		float3 diffuse = float3::one;
		float3 emission = float3::zero;
	};

	// Mesh-local triangle trees survive rigid transform changes. Skinned meshes
	// retain the same topology and only refit their bounds to the current pose.
	struct Tree
	{
		struct Face
		{
			unsigned a, b, c;
		};
		struct Node
		{
			AABB bounds;
			size_t start, count;
			size_t right = 0;
		};
		std::vector<Face> faces;
		std::vector<Node> nodes;
		const Meshe* mesh = nullptr;
		Graphics::Handle handle = 0;
		bool used = false;
		int idle = 0;

		void Bounds(Node& node)
		{
			node.bounds.SetNegativeInfinity();
			for (size_t i = node.start; i < node.start + node.count; ++i)
			{
				const Tree::Face& face = faces[i];
				node.bounds.Enclose(mesh->vertices[face.a].position);
				node.bounds.Enclose(mesh->vertices[face.b].position);
				node.bounds.Enclose(mesh->vertices[face.c].position);
			}
		}

		size_t Build(size_t start, size_t count)
		{
			size_t own = nodes.size();
			Tree::Node& node = nodes.emplace_back();
			node.start = start;
			node.count = count;
			Bounds(node);
			if (count <= 8)
				return own;
			float3 size = node.bounds.Size();
			int axis = size.y > size.x ? 1 : 0;
			if (size.z > size[axis])
				axis = 2;
			auto center = [&](const Face& face)
			{
				const std::vector<Vertex>& v = mesh->vertices;
				return v[face.a].position[axis] + v[face.b].position[axis] + v[face.c].position[axis];
			};
			const size_t half = count / 2;
			std::vector<Tree::Face>::iterator first = faces.begin() + start;
			std::nth_element(first, first + half, first + count, [&](const Face& a, const Face& b)
			{
				return center(a) < center(b);
			});
			Build(start, half);
			const size_t right = Build(start + half, count - half);
			nodes[own].right = right;
			return own;
		}

		void Prepare(const Meshe& source, Graphics::Handle current, bool animated)
		{
			if (used)
				return;
			used = true;
			const std::vector<unsigned int>& indices = source.indices;
			size_t count = (indices.empty() ? source.vertices.size() : indices.size()) / 3;
			if (handle != current || mesh != &source || count != faces.size())
			{
				mesh = &source;
				handle = current;
				faces.clear();
				nodes.clear();
				faces.reserve(count);
				for (size_t i = 0; i < count * 3; i += 3)
				{
					const auto index = [&](size_t j)
					{
						return indices.empty() ? unsigned(j) : indices[j];
					};
					Face face{index(i), index(i + 1), index(i + 2)};
					if (std::max({face.a, face.b, face.c}) < source.vertices.size())
						faces.push_back(face);
				}
				if (!faces.empty())
					Build(0, faces.size());
			}
			else if (animated)
			{
				for (size_t i = nodes.size(); i-- > 0;)
				{
					Tree::Node& node = nodes[i];
					if (node.right)
					{
						node.bounds = nodes[i + 1].bounds;
						node.bounds.Enclose(nodes[node.right].bounds);
					}
					else
						Bounds(node);
				}
			}
		}

		bool Trace(size_t index, const Surface& surface, const Beam& ray, Hit& hit, bool any) const
		{
			const Tree::Node& node = nodes[index];
			if (!ray.Reaches(node.bounds, hit.distance))
				return false;
			if (node.right)
			{
				bool left = Trace(index + 1, surface, ray, hit, any);
				if (any && left)
					return true;
				return Trace(node.right, surface, ray, hit, any) || left;
			}
			bool found = false;
			for (size_t i = node.start; i < node.start + node.count; ++i)
			{
				const Tree::Face& face = faces[i];
				const Vertex& a = mesh->vertices[face.a];
				const Vertex& b = mesh->vertices[face.b];
				const Vertex& c = mesh->vertices[face.c];
				float3 ab = b.position - a.position;
				float3 ac = c.position - a.position;
				float3 p = ray.direction.Cross(ac);
				float det = ab.Dot(p);
				if (fabsf(det) < 1e-12f)
					continue;
				float3 t = ray.origin - a.position;
				float u = t.Dot(p) / det;
				if (u < 0 || u > 1)
					continue;
				float3 q = t.Cross(ab);
				float v = ray.direction.Dot(q) / det;
				if (v < 0 || u + v > 1)
					continue;
				float distance = ac.Dot(q) / det;
				if (distance <= .0001f || distance >= hit.distance)
					continue;
				if (any && surface.cutoff <= 0)
					return true;
				float w = 1 - u - v;
				float2 uv = a.texCoords * w + b.texCoords * u + c.texCoords * v;
				float2 uv1 = a.uv1 * w + b.uv1 * u + c.uv1 * v;
				float4 base = surface.color.Mul(surface.albedo.Read(uv, uv1));
				if (surface.painted)
					base = base.Mul(a.color * w + b.color * u + c.color * v);
				if (base.w < surface.cutoff)
					continue;
				if (any)
					return true;
				found = true;
				hit.distance = distance;
				hit.normal = ab.Cross(ac) * (det > 0 ? 1.f : -1.f);
				hit.diffuse = base.xyz() * (1 - surface.metallic * surface.metal.Read(uv, uv1).z);
				hit.emission = surface.emission.Mul(surface.glow.Read(uv, uv1).xyz());
			}
			return found;
		}
	};

	struct Instance
	{
		ComponentMeshRenderer* renderer;
		Graphics::Handle handle;
		AABB box;
		float4x4 inverse, normals;
		Surface surface;
		uint32_t layer;
		mutable const Tree* tree = nullptr;
	};

	const std::array<float3, 32>& Directions()
	{
		static const std::array<float3, 32> rays = []()
		{
			std::array<float3, 32> directions{};
			for (int i = 0; i < 6; ++i)
			{
				directions[i] = float3::zero;
				directions[i][i % 3] = i < 3 ? 1.f : -1.f;
			}
			for (int i = 0; i < 8; ++i)
			{
				directions[6 + i] = float3(i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, i & 4 ? 1.f : -1.f) * .577350269f;
			}
			// Opposed pairs make uniform incident lighting exactly isotropic.
			for (int i = 0; i < 9; ++i)
			{
				float y = (i + .5f) / 9;
				float r = sqrtf(1 - y * y);
				float angle = i * 2.39996323f;
				directions[14 + i * 2] = float3(r * cosf(angle), y, r * sinf(angle));
				directions[15 + i * 2] = -directions[14 + i * 2];
			}
			return directions;
		}();
		return rays;
	}
}

struct DynamicIrradiance::Geometry
{
	struct Group
	{
		AABB box;
		size_t start, count;
		size_t right = 0;
	};
	mutable std::unordered_map<const Meshe*, Tree> trees;
	std::vector<Instance> instances, previous;
	std::vector<Graphics::LightData> lights;
	std::vector<AABB> changes;
	std::vector<size_t> order;
	std::vector<Group> groups;
	float3 solar = float3::zero;
	float4 sky = float4(0, 0, 0, 0);
	float4 cloudLayer = float4(0, 0, 0, 0);
	uint32_t sunId = 0;

	void Changed(const AABB& box)
	{
		// Cap the scheduling work in a crowd. Every probe still ages normally.
		if (changes.size() < 64)
			changes.push_back(box);
	}

	void Refit()
	{
		for (size_t i = groups.size(); i-- > 0;)
		{
			DynamicIrradiance::Geometry::Group& group = groups[i];
			if (group.right)
			{
				group.box = groups[i + 1].box;
				group.box.Enclose(groups[group.right].box);
				continue;
			}
			group.box.SetNegativeInfinity();
			for (size_t j = group.start; j < group.start + group.count; ++j)
				group.box.Enclose(instances[order[j]].box);
		}
	}

	size_t Partition(size_t start, size_t count)
	{
		const size_t index = groups.size();
		DynamicIrradiance::Geometry::Group& group = groups.emplace_back();
		group.start = start;
		group.count = count;
		group.box.SetNegativeInfinity();
		for (size_t i = start; i < start + count; ++i)
			group.box.Enclose(instances[order[i]].box);
		if (count <= 6)
			return index;
		const float3 size = group.box.Size();
		int axis = size.y > size.x ? 1 : 0;
		if (size.z > size[axis])
			axis = 2;
		size_t half = count / 2;
		std::vector<uint64_t>::iterator first = order.begin() + start;
		std::nth_element(first, first + half, first + count, [&](size_t a, size_t b)
		{
			return instances[a].box.CenterPoint()[axis] < instances[b].box.CenterPoint()[axis];
		});
		Partition(start, half);
		const size_t right = Partition(start + half, count - half);
		groups[index].right = right;
		return index;
	}

	void Gather(const RenderScene& scene)
	{
		changes.clear();
		for (size_t i = 0; i < std::max(lights.size(), scene.lights.size()); ++i)
		{
			if (i < lights.size() && i < scene.lights.size() && !memcmp(&lights[i], &scene.lights[i], sizeof(Graphics::LightData)))
				continue;
			if (i < lights.size() && lights[i].position[3] > 0)
				Changed(AABB(ReadVector(lights[i].position), ReadVector(lights[i].position)));
			if (i < scene.lights.size() && scene.lights[i].position[3] > 0)
				Changed(AABB(ReadVector(scene.lights[i].position), ReadVector(scene.lights[i].position)));
		}
		lights = scene.lights;
		bool moved = false;
		bool rebuild = false;
		previous.swap(instances);
		instances.clear();
		for (std::pair<const Meshe* const, Tree>& meshEntry : trees)
		{
			Tree& tree = meshEntry.second;
			tree.idle = tree.used ? 0 : tree.idle + 1;
			tree.used = false;
		}
		std::erase_if(trees, [](const std::pair<const Meshe* const, Tree>& pair)
		{
			return pair.second.idle > 60;
		});
		for (const RenderItem& item : scene.items)
		{
			ComponentMeshRenderer& renderer = *item.component;
			std::shared_ptr<Material> material = renderer.GetSharedMaterial();
			if (!material || material->Transparent() || material->HasFeature(ShaderFeature::Decal))
				continue;
			ResourceMesh* resource = renderer.Resource();
			if (!resource || !resource->meshRenderer || !item.bounds.IsFinite())
				continue;
			Graphics::Handle handle = resource->meshRenderer->Geometry();
			float4x4 inverse = item.pose.Transposed();
			if (!inverse.Inverse())
				continue;
			float4x4 normals = inverse;
			normals.SetTranslatePart(float3::zero);
			uint32_t layer = renderer.castShadows ? 1u << renderer.owner->layer : 0;
			const size_t index = instances.size();
			Instance& next = instances.emplace_back(
				Instance{&renderer, handle, item.bounds, inverse, normals.Transposed(), Surface(renderer, *material), layer});
			if (index >= previous.size() || previous[index].renderer != &renderer || previous[index].handle != handle)
			{
				rebuild = true;
				Changed(next.box);
				if (index < previous.size())
					Changed(previous[index].box);
				continue;
			}
			const Instance& old = previous[index];
			const bool displaced = old.box.minPoint.DistanceSq(next.box.minPoint) > 0 || old.box.maxPoint.DistanceSq(next.box.maxPoint) > 0;
			moved |= displaced;
			if (displaced || !old.inverse.Equals(next.inverse) || !old.surface.Matches(next.surface) || old.layer != layer)
			{
				if (displaced)
					Changed(old.box);
				Changed(next.box);
			}
		}
		for (size_t i = instances.size(); i < previous.size(); ++i)
			Changed(previous[i].box);
		if (!rebuild && previous.size() == instances.size())
		{
			if (moved)
				Refit();
			return;
		}
		groups.clear();
		order.resize(instances.size());
		std::iota(order.begin(), order.end(), size_t(0));
		if (!order.empty())
			Partition(0, order.size());
	}

	const Instance* Trace(const Beam& ray, Hit& hit, bool shadow, size_t index = 0, uint32_t mask = UINT32_MAX) const
	{
		if (groups.empty())
			return nullptr;
		const DynamicIrradiance::Geometry::Group& group = groups[index];
		if (!ray.Reaches(group.box, hit.distance))
			return nullptr;
		if (group.right)
		{
			const Instance* left = Trace(ray, hit, shadow, index + 1, mask);
			if (shadow && left)
				return left;
			const Instance* right = Trace(ray, hit, shadow, group.right, mask);
			return right ? right : left;
		}
		const Instance* nearest = nullptr;
		for (size_t i = group.start; i < group.start + group.count; ++i)
		{
			const Instance& instance = instances[order[i]];
			if ((shadow && !(instance.layer & mask)) || !ray.Reaches(instance.box, hit.distance))
				continue;
			// Only materialize a CPU skin or refit its acceleration structure if
			// a scheduled ray actually overlaps this actor's world bounds.
			if (!instance.tree)
			{
				const Meshe* mesh = instance.renderer->VisualMesh();
				if (!mesh || mesh->vertices.empty())
					continue;
				Tree& tree = trees[mesh];
				tree.Prepare(*mesh, instance.handle, instance.renderer->skinIndex >= 0);
				instance.tree = &tree;
			}
			if (instance.tree->nodes.empty())
				continue;
			const float4x4& m = instance.inverse;
			const Beam local(m.TransformPos(ray.origin), m.TransformDir(ray.direction));
			if (!instance.tree->Trace(0, instance.surface, local, hit, shadow))
				continue;
			if (shadow)
				return &instance;
			nearest = &instance;
		}
		return nearest;
	}

	float3 Bounce(const RenderScene& scene, const Beam& ray, const Hit& hit, const Instance& surface) const
	{
		float3 n = surface.normals.TransformDir(hit.normal);
		if (n.LengthSq() < 1e-12f)
			return hit.emission;
		n.Normalize();
		float3 position = ray.origin + ray.direction * hit.distance + n * .001f;
		float3 reflected = float3::zero;
		for (const Graphics::LightData& light : scene.lights)
		{
			const bool area = light.spot[2] == 3;
			const float3 axis = ReadVector(light.direction);
			const float3 offset = ReadVector(light.position) - position;
			const bool isSun = sunId && light.spot[3] == sunId;
			const float3 energy = isSun ? solar : ReadVector(light.color);
			float fade = 1;
			float3 u = float3::zero, v = float3::zero;
			if (light.position[3] > 0)
			{
				float ratio = offset.LengthSq() / std::max(1e-8f, light.color[3] * light.color[3]);
				if (ratio >= 1)
					continue;
				fade = 1 - ratio * ratio;
				if (area)
				{
					if (offset.Dot(axis) >= 0)
						continue;
					float3 basis = (fabsf(axis.y) < .99f ? float3::unitY : float3::unitX).Cross(axis).Normalized();
					float roll = light.position[3] - 4;
					float3 right = basis * cosf(roll) + axis.Cross(basis) * sinf(roll);
					u = right * (light.spot[0] * .25f);
					v = axis.Cross(right) * (light.spot[1] * .25f);
				}
			}
			uint32_t mask = UINT32_MAX;
			if (light.direction[3] >= 0)
			{
				for (const ShadowRequest& request : scene.shadows)
				{
					if (request.id == uint32_t(light.spot[3]))
						mask = uint32_t(request.settings.mask);
				}
			}
			const int taps = area ? 4 : 1;
			for (int i = 0; i < taps; ++i)
			{
				float3 direction = -axis;
				float attenuation = 1;
				Hit blocker{1e6f};
				if (light.position[3] > 0)
				{
					float3 delta = offset + (i & 1 ? u : -u) + (i & 2 ? v : -v);
					float squared = std::max(.0001f, delta.LengthSq());
					blocker.distance = sqrtf(squared);
					direction = delta / blocker.distance;
					float facing = -direction.Dot(axis);
					float cone = std::clamp(facing * light.spot[0] + light.spot[1], 0.f, 1.f);
					attenuation = area ? std::max(0.f, facing) / (squared + .079577f * light.spot[0] * light.spot[1]) : cone * cone / squared;
				}
				float amount = n.Dot(direction) * attenuation * fade * fade;
				if (amount <= 0 || (light.direction[3] >= 0 && Trace(Beam(position, direction), blocker, true, 0, mask)))
					continue;
				if (isSun && cloudLayer.z > 0)
				{
					float visibility = Clouds::LS_CloudTransmission(position, direction, sky, cloudLayer);
					amount *= std::lerp(1.f, visibility, cloudLayer.z);
				}
				reflected += energy * (amount * .318309886f / taps);
			}
		}
		return hit.emission + reflected.Mul(hit.diffuse);
	}

	void Sample(Graphics::IrradianceProbe& probe, const RenderScene& scene, float3 position, float spacing)
	{
		float3 sum = float3::zero;
		float misses = 0;
		float3 moment[4] = {float3::zero, float3::zero, float3::zero, float3::zero};
		uint32_t diagonals[2]{};
		const std::array<float3, 32>& rays = Directions();
		for (size_t i = 0; i < rays.size(); ++i)
		{
			Beam ray(position, rays[i]);
			Hit hit{spacing * 8};
			const Instance* surface = Trace(ray, hit, false);
			if (i < 3)
				probe.positive[i] = hit.distance / spacing;
			else if (i < 6)
				probe.negative[i - 3] = hit.distance / spacing;
			else if (i < 14)
			{
				const unsigned int octant = unsigned(i - 6);
				const uint32_t depth = uint32_t(std::clamp(roundf(8 * hit.distance / spacing), 0.f, 15.f));
				diagonals[octant / 4] |= depth << (4 * (octant % 4));
			}
			if (surface)
			{
				const float3 radiance = Bounce(scene, ray, hit, *surface);
				sum += radiance;
				for (int channel = 0; channel < 3; ++channel)
					moment[channel] += ray.direction * radiance[channel];
			}
			else
			{
				misses += 1;
				moment[3] += ray.direction;
			}
		}
		probe.negative[3] = float(diagonals[0]);
		probe.positive[3] = float(diagonals[1]);
		// First-order spherical irradiance is mean + 2 * dot(n, first moment).
		// Normalize moments by channel energy before quantizing the three axes.
		for (int channel = 0; channel < 4; ++channel)
		{
			float energy = channel < 3 ? sum[channel] : misses;
			uint32_t packed = 0;
			for (int axis = 0; axis < 3; ++axis)
			{
				float value = moment[channel][axis] / std::max(energy, 1e-8f);
				packed |= uint32_t(511 + roundf(511 * std::clamp(value, -1.f, 1.f))) << (10 * axis);
			}
			probe.direction[channel] = packed;
		}
		float3 color = (sum / float(rays.size())).Clamp(0.f, 65504.f);
		for (int i = 0; i < 3; ++i)
			probe.light[i] = color[i];
		probe.light[3] = 1 + misses / float(rays.size());
	}
};

DynamicIrradiance::DynamicIrradiance() : geometry(std::make_unique<Geometry>())
{
}

DynamicIrradiance::~DynamicIrradiance() = default;

namespace
{
	float3 RootPosition(int index, float3 origin, float spacing)
	{
		return origin + float3(float(index % 5), float(index / 5 % 4), float(index / 20)) * spacing;
	}

	// Refine coarse probes close to geometry with a steep change in visibility.
	// Lower resolution samples stay present underneath the detail region while it warms up.
	float4 Refine(std::span<const Graphics::IrradianceProbe> probes, float3 origin, float spacing, std::span<const float4> existing)
	{
		float best = 0;
		float4 result(0, 0, 0, 0);
		for (int i = 0; i < Graphics::irradianceCount; ++i)
		{
			const Graphics::IrradianceProbe& probe = probes[i];
			if (probe.light[3] < 1)
				return float4(0, 0, 0, 0);
			float3 center = RootPosition(i, origin, spacing);
			bool occupied = false;
			for (const float4& other : existing)
			{
				if (other.w > 0 && other.xyz().DistanceSq(center) < spacing * spacing)
					occupied = true;
			}
			if (occupied)
				continue;
			float score = 0;
			for (int axis = 0; axis < 3; ++axis)
			{
				const float a = std::min(probe.positive[axis], 1.f);
				const float b = std::min(probe.negative[axis], 1.f);
				score += 1 - std::min(a, b) + std::abs(a - b);
			}
			if (score <= best)
				continue;
			best = score;
			result = float4(center, spacing * .5f);
		}
		return result;
	}
}

void DynamicIrradiance::Bind(const RenderScene& scene, const SceneLighting& lighting, Graphics::ViewData& view, uint64_t frame)
{
	const float3 start = lighting.giCenter - float3(2, 1.5f, 2) * lighting.giSpacing;
	if (spacing != lighting.giSpacing || !origin.Equals(start))
	{
		origin = start;
		spacing = lighting.giSpacing;
		lastFrame = UINT64_MAX;
		sequence = 0;
		age = {};
		for (float4& region : regions)
			region = float4(0, 0, 0, 0);
		probes = {};
	}
	if (lastFrame != frame)
	{
		std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
		geometry->solar = ReadVector(view.worldRadiance);
		geometry->sunId = view.worldSun[3] > 0 ? scene.sunId : 0;
		geometry->sky = float4(ReadVector(view.worldSky), view.worldSky[3]);
		geometry->cloudLayer = float4(ReadVector(view.cloudLayer), view.cloudLayer[3]);
		geometry->Gather(scene);
		struct Candidate
		{
			int index;
			float3 position;
			float step;
			float priority;
		};
		std::array<Candidate, Graphics::irradianceCapacity> queue;
		int count = 0;
		auto schedule = [&](int index, float3 position, float step)
		{
			float priority = float(sequence - age[index]);
			if (!age[index])
				priority += Graphics::irradianceCapacity * 2;
			float distance = 9;
			for (const AABB& change : geometry->changes)
				distance = std::min(distance, change.ClosestPoint(position).DistanceSq(position) / (step * step));
			// Changes can move a probe up one update cycle, but cannot starve the rest.
			priority += (1 - distance / 9) * Graphics::irradianceCapacity;
			queue[count++] = {index, position, step, priority};
		};
		for (int i = 0; i < Graphics::irradianceCount; ++i)
			schedule(i, RootPosition(i, origin, spacing), spacing);
		for (size_t i = 0; i < regions.size(); ++i)
		{
			const int first = Graphics::irradianceCount + int(i) * Graphics::detailProbeCount;
			float4 region(0, 0, 0, 0);
			if (i < lighting.giVolumes.size())
				region = float4(lighting.giVolumes[i].center, lighting.giVolumes[i].spacing);
			else if (lighting.giAdaptive)
				region = Refine(probes, origin, spacing, std::span<const float4>(regions.data(), i));
			if (regions[i].w != region.w || !regions[i].xyz().Equals(region.xyz()))
			{
				regions[i] = region;
				std::fill_n(probes.begin() + first, Graphics::detailProbeCount, Graphics::IrradianceProbe{});
				std::fill_n(age.begin() + first, Graphics::detailProbeCount, 0);
			}
			if (region.w <= 0)
				continue;
			for (int j = 0; j < Graphics::detailProbeCount; ++j)
			{
				float3 delta(float(j % 3 - 1), float(j / 3 % 3 - 1), float(j / 9 - 1));
				schedule(first + j, region.xyz() + delta * region.w, region.w);
			}
		}
		updated = std::min(PlayerAPI::GetSettings().graphics.Active().giBudget, count);
		std::partial_sort(queue.begin(), queue.begin() + updated, queue.begin() + count, [](const Candidate& a, const Candidate& b)
		{
			if (a.priority != b.priority)
				return a.priority > b.priority;
			return a.index * 37 % Graphics::irradianceCapacity < b.index * 37 % Graphics::irradianceCapacity;
		});
		for (int i = 0; i < updated; ++i)
		{
			const Candidate& sample = queue[i];
			geometry->Sample(probes[sample.index], scene, sample.position, sample.step);
			age[sample.index] = ++sequence;
		}
		lastFrame = frame;
		milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
	}
	for (int i = 0; i < 3; ++i)
		view.giGrid[i] = origin[i];
	view.giGrid[3] = 1 / spacing;
	for (size_t i = 0; i < regions.size(); ++i)
	{
		const float4& region = regions[i];
		float* grid = view.giVolumes[i];
		for (int axis = 0; axis < 3; ++axis)
			grid[axis] = region[axis] - region.w;
		grid[3] = region.w > 0 ? 1 / region.w : 0;
	}
	view.worldRadiance[3] = lighting.giStrength;
	std::copy(probes.begin(), probes.end(), view.giProbes);
}

double DynamicIrradiance::Milliseconds() const
{
	return milliseconds;
}

int DynamicIrradiance::Updated() const
{
	return updated;
}
