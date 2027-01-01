#define NOMINMAX
#include "BackgroundJobManager.h"
#include "PreviewFraming.h"
#include "VaultModel.h"
#include "VaultViewport.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace AssetVault
{
	namespace
	{
		float Saturate(float value)
		{
			return std::clamp(value, 0.f, 1.f);
		}

		float3 Unit(float3 value, float3 fallback)
		{
			float length = value.LengthSq();
			if (length < 1e-16f || !std::isfinite(length))
				return fallback;
			return value / sqrtf(length);
		}

		float RoughnessToAlpha(float roughness)
		{
			float r = std::clamp(roughness, .045f, 1.f);
			return r * r;
		}

		float3 UnpackNormal(float4 value, float scale)
		{
			// Like Textures.hlsl, decode RG so both 127 and 128 are neutral.
			auto decode = [scale](float channel)
			{
				float encoded = channel * 255 - 127.5f;
				return copysignf(std::max(fabsf(encoded) - .5f, 0.f), encoded) * (scale / 127);
			};
			float x = decode(value.x), y = decode(value.y);
			return float3(x, y, sqrtf(Saturate(1 - x * x - y * y)));
		}

		float Linear(uint8_t value)
		{
			static const std::array<float, 256> table = []
			{
				std::array<float, 256> values;
				for (size_t i = 0; i < values.size(); ++i)
				{
					float s = float(i) / 255;
					values[i] = s <= .04045f ? s / 12.92f : powf((s + .055f) / 1.055f, 2.4f);
				}
				return values;
			}();
			return table[value];
		}

		uint8_t Srgb(float value)
		{
			float s = value <= .0031308f ? value * 12.92f : 1.055f * powf(value, 1.f / 2.4f) - .055f;
			return uint8_t(Saturate(s) * 255 + .5f);
		}

		struct Camera
		{
			const ViewportCamera* viewport;
			int width, height;
			float ca, sa, cb, sb;
			float3 center;
			float scale;

			float3 Rotate(float3 p) const
			{
				// Both views reflect the left-handed model into right-handed viewing axes.
				if (viewport)
					return {viewport->right.Dot(p), viewport->up.Dot(p), viewport->back.Dot(p)};
				float z = p.z * ca - p.x * sa;
				return {-p.x * ca - p.z * sa, p.y * cb - z * sb, p.y * sb + z * cb};
			}

			float3 Position(float3 p) const
			{
				float3 q = Rotate(p - center) * scale;
				if (viewport)
					q.z = viewport->distance - q.z;
				return q;
			}

			float3 Project(float3 p) const
			{
				if (viewport)
				{
					p.z = 1.f / p.z;
					float factor = height * .5f * viewport->focal * p.z;
					p.x *= factor;
					p.y *= factor;
				}
				return {width * .5f + p.x, height * .5f - p.y, p.z};
			}
		};

		struct Sampler
		{
			const Ember::Picture* image = nullptr;
			const Animation::SurfaceMap* map = nullptr;
			float cosine = 1, sine = 0;
			bool srgb = false;

			static int Wrap(int i, int length, TextureWrap mode)
			{
				if (i >= 0 && i < length)
					return i;
				if (mode == TextureWrap::Clamp)
					return std::clamp(i, 0, length - 1);
				int period = mode == TextureWrap::Repeat ? length : length * 2;
				i %= period;
				if (i < 0)
					i += period;
				return i < length ? i : period - 1 - i;
			}

			float4 Pixel(int x, int y) const
			{
				x = Wrap(x, image->width, map->sampling.wrapU);
				y = Wrap(y, image->height, map->sampling.wrapV);
				const unsigned char* p = image->rgba.data() + 4 * (y * image->width + x);
				if (srgb)
					return float4(Linear(p[0]), Linear(p[1]), Linear(p[2]), p[3] / 255.f);
				return float4(p[0], p[1], p[2], p[3]) * (1.f / 255);
			}

			float4 Sample(float2 uv, float2 uv1) const
			{
				if (!image)
					return float4(1, 1, 1, 1);
				if (map->uv == 1)
					uv = uv1;
				const float4& t = map->transform;
				float x = (uv.x * t.x * cosine - uv.y * t.y * sine + t.z) * image->width;
				float y = (1 - (uv.x * t.x * sine + uv.y * t.y * cosine + t.w)) * image->height;
				if (!(fabsf(x) < 1e9f && fabsf(y) < 1e9f))
					return float4(1, 1, 1, 1);
				if (map->nearest)
					return Pixel(int(floorf(x)), int(floorf(y)));
				x -= .5f;
				y -= .5f;
				int i = int(floorf(x)), j = int(floorf(y));
				float u = x - i, v = y - j;
				float4 a = Pixel(i, j) * (1 - u) + Pixel(i + 1, j) * u;
				float4 b = Pixel(i, j + 1) * (1 - u) + Pixel(i + 1, j + 1) * u;
				return a * (1 - v) + b * v;
			}
		};

		// Keep the fallback's material channels and height-correlated GGX in
		// sync with StandardInputs and SpecularBRDF, in linear light.
		float3 Direct(float3 n, float3 view, float3 light, float3 diffuse, float3 f0, float alpha)
		{
			float nl = n.Dot(light), nv = n.Dot(view);
			if (nl <= 0 || nv <= 0)
				return float3::zero;
			float3 h = Unit(light + view, float3::unitZ);
			float nh = Saturate(n.Dot(h));
			float a2 = alpha * alpha;
			float denominator = (1 - nh * nh) + nh * nh * a2;
			float distribution = a2 / std::max(3.14159265f * denominator * denominator, 1e-12f);
			float viewMask = nl * sqrtf(nv * nv * (1 - a2) + a2);
			float lightMask = nv * sqrtf(nl * nl * (1 - a2) + a2);
			float ggx = distribution * .5f / std::max(viewMask + lightMask, 1e-6f);
			float grazing = 1 - Saturate(h.Dot(view));
			float squared = grazing * grazing;
			float3 fresnel = f0 + (float3::one - f0) * (squared * squared * grazing);
			return (diffuse.Mul(float3::one - fresnel) * .318309886f + fresnel * ggx) * nl;
		}

		struct Material
		{
			const Animation::Surface* surface;
			Sampler albedo, normal, factors, occlusion, emission;
			bool constantEmission = false;

			Material(const VaultModel& asset, int id)
			{
				static const Animation::Surface fallback;
				std::map<int, Animation::Surface>::const_iterator found = asset.model.materials.find(id);
				surface = found == asset.model.materials.end() ? &fallback : &found->second;
				constantEmission = !surface->maps.contains("emissionMap");
				if (!asset.showTextures || !asset.textures.contains(id))
					return;
				const std::map<std::string, AssetVault::ModelMap>& textures = asset.textures.at(id);
				auto bind = [&](Sampler& sampler, const char* key, bool srgb)
				{
					if (!textures.contains(key) || !surface->maps.contains(key))
						return;
					const AssetVault::ModelMap& item = textures.at(key);
					if (!item.enabled || !item.picture || item.picture->rgba.empty())
						return;
					sampler.image = item.picture.get();
					sampler.map = &surface->maps.at(key);
					sampler.cosine = cosf(sampler.map->rotation);
					sampler.sine = sinf(sampler.map->rotation);
					sampler.srgb = srgb;
				};
				bind(albedo, "albedo", true);
				bind(normal, "normalMap", false);
				bind(factors, "metallicRoughness", false);
				bind(occlusion, "occlusionMap", false);
				bind(emission, "emissionMap", true);
			}

			float4 Shade(
				const Camera& camera, const Vertex& a, const Vertex& b, const Vertex& c, float s, float t, float3 face, float3 view) const
			{
				float w = 1 - s - t;
				float2 uv = a.texCoords * w + b.texCoords * s + c.texCoords * t;
				float2 uv1 = a.uv1 * w + b.uv1 * s + c.uv1 * t;
				float4 color = a.color * w + b.color * s + c.color * t;
				float4 base = surface->color.Mul(color).Mul(albedo.Sample(uv, uv1));
				if (base.w < surface->cutoff)
					return float4(0, 0, 0, 0);
				base.w = surface->blend ? Saturate(base.w) : 1;
				if (surface->unlit || base.w <= 0)
					return base;

				float3 n = Unit(camera.Rotate(a.normal * w + b.normal * s + c.normal * t), face);
				if (normal.image)
				{
					float4 tangent = a.tangent * w + b.tangent * s + c.tangent * t;
					float3 u = camera.Rotate(tangent.xyz());
					u = Unit(u - n * u.Dot(n), float3::unitX);
					// The reflection in Rotate reverses the handedness of the tangent basis.
					float3 v = n.Cross(u) * (tangent.w < 0 ? 1.f : -1.f);
					float3 ts = UnpackNormal(normal.Sample(uv, uv1), surface->normalScale);
					n = Unit(n * ts.z + u * ts.x + v * ts.y, n);
				}
				if (n.Dot(view) < 0)
					n = -n;
				float4 mr = factors.Sample(uv, uv1);
				float metal = surface->pbr ? Saturate(surface->metallic * mr.z) : 0;
				float alpha = RoughnessToAlpha(surface->pbr ? surface->roughness * mr.y : .5f);
				float ao = std::lerp(1.f, occlusion.Sample(uv, uv1).x, surface->occlusionStrength);
				float3 reflectance(Saturate(base.x), Saturate(base.y), Saturate(base.z));
				float3 diffuse = reflectance * (1 - metal);
				float3 f0 = float3::one * (.04f * (1 - metal)) + reflectance * metal;
				float3 result = (diffuse + f0).Mul(float3(.32f, .32f, .34f)) * ao;
				static const float3 key = float3(-.4f, .8f, .45f).Normalized();
				static const float3 fill = float3(.7f, .1f, -.7f).Normalized();
				result += Direct(n, view, key, diffuse, f0, alpha).Mul(float3(.95f, .91f, .86f)) * 3.14159265f;
				result += Direct(n, view, fill, diffuse, f0, alpha).Mul(float3(.47f, .54f, .65f)) * 3.14159265f;
				if (constantEmission || emission.image)
					result += surface->emission.xyz().Mul(emission.Sample(uv, uv1).xyz());
				return float4(result, base.w);
			}
		};

		struct Triangle
		{
			const Vertex *a, *b, *c;
			float3 p, q, r;
			const Material* material;
		};

		void Rasterize(Ember::Picture& target, std::vector<float>& depth, const Camera& camera, const Triangle& tri)
		{
			float3 p = camera.Project(tri.p), q = camera.Project(tri.q), r = camera.Project(tri.r);
			float3 u = q - p, v = r - p;
			float3 cross = u.Cross(v);
			if (!cross.IsFinite() || fabsf(cross.z) < 1e-7f)
				return;
			float inv = 1.f / cross.z;
			// The reflection in Rotate also reverses the winding.
			float3 face(cross.x, -cross.y, cross.z);
			if (camera.viewport)
			{
				face = (tri.r - tri.p).Cross(tri.q - tri.p);
				face.z = -face.z;
			}
			face = Unit(face, float3::unitZ);
			auto edge = [](float value, int size)
			{
				return int(std::clamp(value, 0.f, float(size - 1)));
			};
			int left = edge(std::min({p.x, q.x, r.x}), target.width);
			int right = edge(std::max({p.x, q.x, r.x}), target.width);
			int top = edge(std::min({p.y, q.y, r.y}), target.height);
			int bottom = edge(std::max({p.y, q.y, r.y}), target.height);
			for (int y = top; y <= bottom; ++y)
			{
				float dy = y + .5f - p.y;
				for (int x = left; x <= right; ++x)
				{
					float dx = x + .5f - p.x;
					float s = (dx * v.y - dy * v.x) * inv;
					float t = (dy * u.x - dx * u.y) * inv;
					if (s < 0 || t < 0 || s + t > 1)
						continue;
					float z = p.z + s * u.z + t * v.z;
					int index = y * target.width + x;
					if (z <= depth[index])
						continue;
					float3 view = float3::unitZ;
					if (camera.viewport)
					{
						// Interpolate attributes with reciprocal depth, not screen-space weights.
						s *= q.z / z;
						t *= r.z / z;
						view = Unit(
							float3(target.width * .5f - x - .5f, y + .5f - target.height * .5f, target.height * .5f * camera.viewport->focal),
							float3::unitZ);
					}
					float4 color = tri.material->Shade(camera, *tri.a, *tri.b, *tri.c, s, t, face, view);
					if (!color.IsFinite() || color.w <= 0)
						continue;
					unsigned char* pixel = target.rgba.data() + 4 * index;
					if (color.w >= 1)
						depth[index] = z;
					else if (pixel[3])
					{
						float alpha = pixel[3] * (1 - color.w) / 255;
						float3 background = float3(Linear(pixel[0]), Linear(pixel[1]), Linear(pixel[2]));
						float coverage = color.w + alpha;
						color = float4((color.xyz() * color.w + background * alpha) / coverage, coverage);
					}
					pixel[0] = Srgb(color.x);
					pixel[1] = Srgb(color.y);
					pixel[2] = Srgb(color.z);
					pixel[3] = uint8_t(color.w * 255 + .5f);
				}
			}
		}

		void DrawTriangle(Ember::Picture& target, std::vector<float>& depth, const Camera& camera, const Triangle& tri)
		{
			if (!camera.viewport || std::min({tri.p.z, tri.q.z, tri.r.z}) >= camera.viewport->nearPlane)
			{
				Rasterize(target, depth, camera, tri);
				return;
			}

			// A triangle crossing the near plane becomes a triangle or quad.
			// Clip before projecting so the part behind the camera never flips.
			float plane = camera.viewport->nearPlane;
			if (std::max({tri.p.z, tri.q.z, tri.r.z}) < plane)
				return;
			struct Corner
			{
				const Vertex* vertex;
				float3 point;
			};
			Corner corners[] = {{tri.a, tri.p}, {tri.b, tri.q}, {tri.c, tri.r}};
			Corner polygon[4];
			Vertex cuts[2];
			int count = 0, cut = 0;
			Corner previous = corners[2];
			for (Corner current : corners)
			{
				if ((previous.point.z < plane) != (current.point.z < plane))
				{
					float t = (plane - previous.point.z) / (current.point.z - previous.point.z);
					const Vertex& a = *previous.vertex;
					const Vertex& b = *current.vertex;
					Vertex& v = cuts[cut++];
					v.position = a.position * (1 - t) + b.position * t;
					v.normal = a.normal * (1 - t) + b.normal * t;
					v.texCoords = a.texCoords * (1 - t) + b.texCoords * t;
					v.uv1 = a.uv1 * (1 - t) + b.uv1 * t;
					v.color = a.color * (1 - t) + b.color * t;
					v.tangent = a.tangent * (1 - t) + b.tangent * t;
					float3 point = previous.point * (1 - t) + current.point * t;
					point.z = plane;
					polygon[count++] = {&v, point};
				}
				if (current.point.z >= plane)
					polygon[count++] = current;
				previous = current;
			}
			for (int i = 2; i < count; ++i)
			{
				Rasterize(target, depth, camera,
					{polygon[0].vertex, polygon[i - 1].vertex, polygon[i].vertex, polygon[0].point, polygon[i - 1].point, polygon[i].point,
						tri.material});
			}
		}

		bool ClipLine(float3& a, float3& b, int axis, float low, float high)
		{
			if (a[axis] > b[axis])
				std::swap(a, b);
			if (b[axis] < low || a[axis] > high)
				return false;
			float3 delta = b - a;
			if (b[axis] > high)
				b = a + delta * ((high - a[axis]) / delta[axis]);
			if (a[axis] < low)
				a += delta * ((low - a[axis]) / delta[axis]);
			return true;
		}

		void DrawBones(Ember::Picture& target, const Camera& camera, const Animation::Rig& rig, const std::vector<float4x4>& world)
		{
			int size = std::min(target.width, target.height);
			auto dot = [&](float3 p, int radius, bool joint, bool outline)
			{
				if (!(p.x >= -radius && p.y >= -radius && p.x < target.width + radius && p.y < target.height + radius))
					return;
				for (int y = int(p.y) - radius; y <= int(p.y) + radius; ++y)
				{
					for (int x = int(p.x) - radius; x <= int(p.x) + radius; ++x)
					{
						if (x < 0 || x >= target.width || y < 0 || y >= target.height)
							continue;
						int dx = x - int(p.x), dy = y - int(p.y);
						if (dx * dx + dy * dy > radius * radius)
							continue;
						unsigned char* px = target.rgba.data() + 4 * (y * target.width + x);
						px[0] = outline ? 74 : 255;
						px[1] = outline ? 47 : (joint ? 240 : 149);
						px[2] = outline ? 31 : (joint ? 202 : 72);
						px[3] = 255;
					}
				}
			};
			size_t count = std::min(world.size(), rig.bones.size());
			// A scene also contains mesh nodes and FBX pivot helpers. Connect
			// actual joints across them without changing the sampled hierarchy.
			std::vector<bool> visible(count);
			for (const Animation::Skin& skin : rig.skins)
			{
				for (const Animation::Joint& joint : skin.joints)
				{
					if (size_t(joint.bone) < count)
						visible[joint.bone] = true;
				}
			}
			if (std::ranges::count(visible, true) < 2)
			{
				for (size_t i = 0; i < count; ++i)
				{
					const std::string& name = rig.bones[i].name;
					if (name.contains("_$AssimpFbx$_"))
						continue;
					if (rig.bones[i].rest.position.LengthSq() == 0 &&
						(name == "RootNode" || name == "Armature" || name == "Skeleton" || name == "Geometry"))
						continue;
					visible[i] = true;
				}
			}
			for (size_t i = 0; i < count; ++i)
			{
				if (!visible[i])
					continue;
				int parent = rig.bones[i].parent;
				while (size_t(parent) < i && !visible[parent])
					parent = rig.bones[parent].parent;
				if (parent < 0 || size_t(parent) >= count)
					continue;
				float3 a = camera.Position(world[parent].TranslatePart());
				float3 b = camera.Position(world[i].TranslatePart());
				const AssetVault::ViewportCamera* viewport = camera.viewport;
				if (viewport && !ClipLine(a, b, 2, viewport->nearPlane, viewport->farPlane))
					continue;
				a = camera.Project(a);
				b = camera.Project(b);
				int radius = std::max(1, size / 192);
				if (viewport &&
					(!ClipLine(a, b, 0, float(-radius), float(target.width + radius)) ||
						!ClipLine(a, b, 1, float(-radius), float(target.height + radius))))
					continue;
				float3 delta = b - a;
				if (!delta.IsFinite())
					continue;
				float limit = std::max(target.width, target.height) * 4.f;
				int steps = int(std::clamp(std::max(fabsf(delta.x), fabsf(delta.y)), 1.f, limit));
				if (viewport)
				{
					for (int j = 0; j <= steps; ++j)
						dot(a + delta * (float(j) / steps), radius + 1, false, true);
				}
				for (int j = 0; j <= steps; ++j)
					dot(a + delta * (float(j) / steps), radius, false, false);
			}
			for (size_t i = 0; i < count; ++i)
			{
				if (!visible[i])
					continue;
				float3 p = camera.Position(world[i].TranslatePart());
				if (camera.viewport && (p.z < camera.viewport->nearPlane || p.z > camera.viewport->farPlane))
					continue;
				p = camera.Project(p);
				int radius = 1 + size / 170;
				if (camera.viewport)
					dot(p, radius + 1, true, true);
				dot(p, radius, true, false);
			}
		}
	}

	Ember::Picture RenderModel(const VaultModel& asset, const std::vector<std::vector<Vertex>>& posed, int size, float yaw, float pitch,
		float3 center, float span, const std::vector<float4x4>& world, const ViewportCamera* viewport)
	{
		int width = viewport ? viewport->width : size;
		int height = viewport ? viewport->height : size;
		if (width <= 0 || width > 4096 || height <= 0 || height > 4096)
			throw std::runtime_error("Invalid model preview size.");
		if (!std::isfinite(span) || span <= 0)
			span = 1;
		float scale = viewport ? 1.f / span : size * PreviewFraming::fill / span;
		Camera camera{viewport, width, height, cosf(yaw), sinf(yaw), cosf(pitch), sinf(pitch), center, scale};
		Ember::Picture target{width, height};
		target.rgba.resize(width * height * 4);
		float farDepth = viewport ? 1.f / viewport->farPlane : -std::numeric_limits<float>::max();
		std::vector<float> depth(width * height, farDepth);
		std::vector<Triangle> transparent;
		std::map<int, Material> materials;
		std::vector<float3> positions;
		for (size_t i = 0; i < asset.model.parts.size(); ++i)
		{
			BackgroundJobManager::ThrowIfCancelled();
			const Animation::Part& part = asset.model.parts[i];
			const std::vector<Vertex>& points = posed.empty() ? part.mesh.vertices : posed.at(i);
			if (points.empty())
				continue;
			AssetVault::Material& material = materials.try_emplace(part.sourceMaterial, asset, part.sourceMaterial).first->second;
			positions.clear();
			positions.reserve(points.size());
			for (const Vertex& vertex : points)
				positions.push_back(camera.Position(vertex.position));
			const std::vector<unsigned int>& indices = part.mesh.indices;
			for (size_t j = 0; j + 2 < indices.size(); j += 3)
			{
				if (j % (3 * 256) == 0)
					BackgroundJobManager::ThrowIfCancelled();
				unsigned int a = indices[j], b = indices[j + 1], c = indices[j + 2];
				if (std::max({a, b, c}) >= points.size())
					continue;
				Triangle tri{&points[a], &points[b], &points[c], positions[a], positions[b], positions[c], &material};
				if (!tri.p.IsFinite() || !tri.q.IsFinite() || !tri.r.IsFinite())
					continue;
				if (material.surface->blend)
					transparent.push_back(tri);
				else
					DrawTriangle(target, depth, camera, tri);
			}
		}
		std::ranges::sort(transparent, {}, [viewport](const Triangle& tri)
		{
			float z = tri.p.z + tri.q.z + tri.r.z;
			return viewport ? -z : z;
		});
		for (size_t i = 0; i < transparent.size(); ++i)
		{
			if (i % 256 == 0)
				BackgroundJobManager::ThrowIfCancelled();
			DrawTriangle(target, depth, camera, transparent[i]);
		}
		if (!world.empty())
			DrawBones(target, camera, asset.model.rig, world);
		return target;
	}
}
