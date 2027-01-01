#include "IndirectBake.h"
#include "BackgroundJobManager.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <thread>

namespace IndirectBake
{
	float4 Texture::Sample(float2 uv, bool panorama) const
	{
		auto wrap = [](float t, TextureWrap mode)
		{
			if (mode == TextureWrap::Repeat)
				return t - floorf(t);
			if (mode == TextureWrap::Mirror)
				return 1 - fabsf(1 - (t - 2 * floorf(.5f * t)));
			return std::clamp(t, 0.f, 1.f);
		};
		const TextureWrap wrapU = panorama ? TextureWrap::Repeat : sampling.wrapU;
		const TextureWrap wrapV = panorama ? TextureWrap::Clamp : sampling.wrapV;
		const float u = wrap(uv.x, wrapU) * width;
		const float v = wrap(uv.y, wrapV) * height;
		if (nearest && !panorama)
			return pixels[std::min(int(v), height - 1) * width + std::min(int(u), width - 1)];

		auto address = [](int cell, int extent, TextureWrap mode)
		{
			if (mode == TextureWrap::Repeat)
				return (cell + extent) % extent;
			return std::clamp(cell, 0, extent - 1);
		};
		const float x = u - .5f;
		const float y = v - .5f;
		const int left = address(int(floorf(x)), width, wrapU);
		const int right = address(int(floorf(x)) + 1, width, wrapU);
		auto row = [&](int index)
		{
			const int offset = address(index, height, wrapV) * width;
			const float4& a = pixels[offset + left];
			const float4& b = pixels[offset + right];
			return a + (b - a) * (x - floorf(x));
		};
		const float4 low = row(int(floorf(y)));
		return low + (row(int(floorf(y)) + 1) - low) * (y - floorf(y));
	}
}

namespace
{
	using namespace IndirectBake;
	constexpr float pi = 3.14159265f;
	constexpr float bias = 0.0005f;

	float3 RGB(const float* p)
	{
		return {p[0], p[1], p[2]};
	}

	template<typename T> T Interpolate(const T (&values)[3], float2 uv)
	{
		return values[0] + (values[1] - values[0]) * uv.x + (values[2] - values[0]) * uv.y;
	}

	float3 Normal(const Face& face, float2 uv)
	{
		float3 n = Interpolate(face.normal, uv);
		if (n.LengthSq() < 1e-10f)
			n = (face.point[1] - face.point[0]).Cross(face.point[2] - face.point[0]);
		return n.LengthSq() > 0 ? n.Normalized() : float3::unitY;
	}

	struct Triangle
	{
		const Face* face;
		const Surface* material;
		float3 center;
	};

	struct Hit
	{
		float distance = 1e30f;
		const Triangle* triangle = nullptr;
		float2 uv = float2::zero;
	};

	struct Bounds
	{
		float3 low = float3::one * 1e30f;
		float3 high = float3::one * -1e30f;

		void Include(float3 p)
		{
			for (int axis = 0; axis < 3; ++axis)
			{
				low[axis] = (std::min)(low[axis], p[axis]);
				high[axis] = (std::max)(high[axis], p[axis]);
			}
		}

		bool Intersects(float3 p, float3 inverse, float end) const
		{
			float start = 0;
			for (int axis = 0; axis < 3; ++axis)
			{
				float a = (low[axis] - p[axis]) * inverse[axis];
				float b = (high[axis] - p[axis]) * inverse[axis];
				start = (std::max)(start, (std::min)(a, b));
				end = (std::min)(end, (std::max)(a, b));
			}
			return end >= start;
		}
	};

	struct Node
	{
		Bounds box;
		size_t begin, end;
		size_t right = 0;
	};

	// Median splits bound traversal depth even for coincident faces. The left child
	// follows the parent in storage, only the right child needs an explicit index.
	class Tracer
	{
	public:
		Tracer(const Scene& scene, std::stop_token stop) : scene(scene), stop(stop)
		{
			for (const IndirectBake::Mesh& mesh : scene.meshes)
			{
				if (!mesh.visible)
					continue;
				const IndirectBake::Surface& surface = scene.surfaces.at(mesh.surface);
				for (const IndirectBake::Face& face : mesh.faces)
				{
					if (stop.stop_requested())
						throw BackgroundJobCancelled();
					const float3* p = face.point;
					for (float3 point : face.point)
					{
						if (!point.IsFinite())
							throw std::runtime_error("Invalid bake geometry.");
					}
					triangles.push_back({&face, &surface, (p[0] + p[1] + p[2]) / 3.f});
				}
			}
			if (triangles.empty())
				throw std::runtime_error("Add opaque, non-skinned meshes to bake indirect light.");
			Build(0, triangles.size());
		}

		const Bounds& Box() const
		{
			return nodes.front().box;
		}

		float3 Sky(float3 d) const
		{
			if (scene.panorama < 0)
				return scene.sky;
			float lon = atan2f(d.x, -d.z) + scene.rotation;
			float lat = asinf(std::clamp(d.y, -1.f, 1.f));
			float4 sample = scene.textures[scene.panorama].Sample({lon / (2 * pi) + .5f, lat / pi + .5f}, true);
			return scene.sky.Mul(sample.xyz());
		}

		float3 Incident(float3 p, float3 d, float3 bounce) const
		{
			Hit hit;
			if (!Trace(0, p, d, Inverse(d), hit, false))
				return Sky(d);
			const IndirectBake::Face& face = *hit.triangle->face;
			const IndirectBake::Surface& surface = *hit.triangle->material;
			float3 n = Normal(face, hit.uv);
			if (n.Dot(d) > 0)
				n = -n;
			float3 at = p + d * hit.distance + n * bias;
			float3 reflected = float3::zero;
			if (scene.sky.MaxElement() > 0)
			{
				// One independent cosine-weighted sample at the bounce point.
				float3 axis = std::abs(n.y) < .95f ? float3::unitY : float3::unitX;
				float3 tangent = axis.Cross(n).Normalized();
				float3 skyRay = tangent * bounce.x + n.Cross(tangent) * bounce.y + n * bounce.z;
				Hit blocker;
				if (!Trace(0, at, skyRay, Inverse(skyRay), blocker, true))
					reflected = Sky(skyRay);
			}
			for (const Graphics::LightData& light : scene.lights)
			{
				float3 toLight = -RGB(light.direction);
				float attenuation = 1;
				Hit shadow;
				if (light.position[3] > 0)
				{
					float3 offset = RGB(light.position) - at;
					float squared = (std::max)(offset.LengthSq(), 1e-4f);
					float radius = light.color[3];
					if (squared >= radius * radius)
						continue;
					shadow.distance = sqrtf(squared);
					toLight = offset / shadow.distance;
					float ratio = squared / (radius * radius);
					float fade = 1 - ratio * ratio;
					float cone = std::clamp((-toLight).Dot(RGB(light.direction)) * light.spot[0] + light.spot[1], 0.f, 1.f);
					attenuation = fade * fade * cone * cone / squared;
					if (light.spot[2] == 3)
					{
						float facing = (std::max)(0.f, (-toLight).Dot(RGB(light.direction)));
						attenuation = fade * fade * facing / (squared + .31831f * light.spot[0] * light.spot[1]);
					}
				}
				float cosine = n.Dot(toLight);
				if (cosine <= 0 || attenuation <= 0)
					continue;
				if (Trace(0, at, toLight, Inverse(toLight), shadow, true))
					continue;
				reflected += RGB(light.color) * (cosine * attenuation / pi);
			}

			float3 diffuse = surface.diffuse.Mul(Interpolate(face.color, hit.uv).xyz());
			if (surface.albedoMap >= 0)
				diffuse = diffuse.Mul(scene.textures[surface.albedoMap].Sample(Interpolate(face.uv, hit.uv)).xyz());
			float metallic = surface.metallic;
			if (surface.metallicMap >= 0)
				metallic *= scene.textures[surface.metallicMap].Sample(Interpolate(face.metallicUV, hit.uv)).z;
			float3 emission = surface.emission;
			if (surface.emissionMap >= 0)
				emission = emission.Mul(scene.textures[surface.emissionMap].Sample(Interpolate(face.emissionUV, hit.uv)).xyz());
			return emission + diffuse.Mul(reflected) * (1 - metallic);
		}

	private:
		const Scene& scene;
		std::stop_token stop;
		std::vector<Triangle> triangles;
		std::vector<Node> nodes;

		static float3 Inverse(float3 d)
		{
			for (int i = 0; i < 3; ++i)
				d[i] = std::abs(d[i]) > 1e-20f ? 1.f / d[i] : 1e20f;
			return d;
		}

		void Build(size_t begin, size_t end)
		{
			if (stop.stop_requested())
				throw BackgroundJobCancelled();
			Bounds box;
			for (size_t i = begin; i < end; ++i)
				for (float3 p : triangles[i].face->point)
					box.Include(p);
			size_t index = nodes.size();
			nodes.push_back({box, begin, end});
			if (end - begin <= 6)
				return;
			float3 extent = box.high - box.low;
			int axis = extent.x > extent.y ? 0 : 1;
			if (extent.z > extent[axis])
				axis = 2;
			size_t mid = (begin + end) / 2;
			std::vector<Triangle>::iterator it = triangles.begin();
			std::nth_element(it + begin, it + mid, it + end, [axis](const Triangle& a, const Triangle& b)
			{
				return a.center[axis] < b.center[axis];
			});
			Build(begin, mid);
			nodes[index].right = nodes.size();
			Build(mid, end);
		}

		bool Trace(size_t index, float3 p, float3 d, float3 inverse, Hit& hit, bool shadow) const
		{
			const Node& node = nodes[index];
			if (!node.box.Intersects(p, inverse, hit.distance))
				return false;
			if (node.right)
			{
				bool left = Trace(index + 1, p, d, inverse, hit, shadow);
				if (left && shadow)
					return true;
				return Trace(node.right, p, d, inverse, hit, shadow) || left;
			}
			bool found = false;
			for (size_t i = node.begin; i < node.end; ++i)
			{
				const Triangle& tri = triangles[i];
				const IndirectBake::Surface& surface = *tri.material;
				if (shadow && !surface.casts)
					continue;
				const IndirectBake::Face& face = *tri.face;
				float3 u = face.point[1] - face.point[0];
				float3 v = face.point[2] - face.point[0];
				float3 c = d.Cross(v);
				float det = u.Dot(c);
				if (std::abs(det) < 1e-10f)
					continue;
				float3 t = p - face.point[0];
				float x = t.Dot(c) / det;
				if (x < 0 || x > 1)
					continue;
				float3 q = t.Cross(u);
				float y = d.Dot(q) / det;
				if (y < 0 || x + y > 1)
					continue;
				float distance = v.Dot(q) / det;
				if (distance <= bias * .1f || distance >= hit.distance)
					continue;
				float2 uv(x, y);
				if (surface.cutoff > 0)
				{
					float alpha = Interpolate(face.color, uv).w;
					if (surface.albedoMap >= 0)
						alpha *= scene.textures[surface.albedoMap].Sample(Interpolate(face.uv, uv)).w;
					if (alpha < surface.cutoff)
						continue;
				}
				hit = {distance, &tri, uv};
				if (shadow)
					return true;
				found = true;
			}
			return found;
		}
	};

	struct Chart
	{
		size_t mesh, face;
		int first;
		float length, height, point;
		int x = 0, y = 0, width = 0, rows = 0;
		size_t pair = SIZE_MAX;
		int otherFirst = 0;
	};

	// Separate per-corner charts keep hard edges and mirrored texture UVs independent.
	// Use the longest edge as the local x axis so the third vertex lies inside it.
	Chart Unwrap(size_t mesh, size_t index, const Face& face)
	{
		int first = 0;
		auto edge = [&](int i)
		{
			return face.point[(i + 1) % 3] - face.point[i];
		};
		for (int i = 1; i < 3; ++i)
			if (edge(i).LengthSq() > edge(first).LengthSq())
				first = i;
		float3 base = edge(first);
		float length = base.Length();
		if (length < 1e-8f)
			return {mesh, index, first, 0, 0, .5f};
		float3 offset = face.point[(first + 2) % 3] - face.point[first];
		float height = offset.Cross(base / length).Length();
		float point = std::clamp(base.Dot(offset) / base.LengthSq(), 0.f, 1.f);
		return {mesh, index, first, length, height, point};
	}

	// Most authored planes and walls are triangle pairs split along a diagonal.
	// Pack each rectangle as one chart to keep its shared edge continuous.
	void AppendCharts(const Mesh& mesh, size_t index, std::vector<Chart>& charts, const std::stop_token& stop)
	{
		using Edge = std::array<float, 6>;
		auto edge = [](float3 a, float3 b)
		{
			return Edge{a.x, a.y, a.z, b.x, b.y, b.z};
		};
		std::map<Edge, size_t> diagonals;
		for (size_t i = 0; i < mesh.faces.size(); ++i)
		{
			if (stop.stop_requested())
				throw BackgroundJobCancelled();
			const IndirectBake::Face& face = mesh.faces[i];
			Chart chart = Unwrap(index, i, face);
			if (!std::isfinite(chart.length) || !std::isfinite(chart.height))
				throw std::runtime_error("Invalid receiver size.");
			const float3& a = face.point[chart.first];
			const float3& b = face.point[(chart.first + 1) % 3];
			const float3& c = face.point[(chart.first + 2) % 3];
			float tolerance = chart.length * .00001f;
			if (chart.height > tolerance && std::abs((a - c).Dot(b - c)) <= tolerance * chart.length)
			{
				std::map<std::array<float, 6>, uint64_t>::iterator other = diagonals.find(edge(b, a));
				if (other != diagonals.end())
				{
					Chart& previous = charts[other->second];
					const IndirectBake::Face& candidate = mesh.faces[previous.face];
					float3 d = candidate.point[(previous.first + 2) % 3];
					if (((a - c) + (b - d)).LengthSq() <= tolerance * tolerance)
					{
						previous.pair = i;
						previous.otherFirst = chart.first;
						previous.length = (b - d).Length();
						previous.height = (a - d).Length();
						diagonals.erase(other);
						continue;
					}
				}
				diagonals.emplace(edge(a, b), charts.size());
			}
			charts.push_back(chart);
		}
	}

	bool Pack(std::vector<Chart>& charts, int resolution, float density)
	{
		int x = 0, y = 0, rows = 0;
		for (Chart& chart : charts)
		{
			chart.width = 3 + (std::max)(1, int(ceilf(chart.length * density)));
			chart.rows = 3 + (std::max)(1, int(ceilf(chart.height * density)));
			if (chart.width > resolution)
				return false;
			if (x + chart.width > resolution)
			{
				x = 0;
				y += rows;
				rows = 0;
			}
			if (y + chart.rows > resolution)
				return false;
			chart.x = x;
			chart.y = y;
			x += chart.width;
			rows = (std::max)(rows, chart.rows);
		}
		return true;
	}

	std::vector<Chart> Layout(const Scene& scene, int resolution, Result& result, const std::stop_token& stop)
	{
		std::vector<Chart> charts;
		result.coordinates.resize(scene.meshes.size());
		float longest = 1e-6f;
		for (size_t i = 0; i < scene.meshes.size(); ++i)
		{
			const IndirectBake::Mesh& mesh = scene.meshes[i];
			if (!mesh.receiver)
				continue;
			if (charts.size() + mesh.faces.size() / 2 > size_t(resolution * resolution / 16))
				throw std::runtime_error("Lightmap full. Raise resolution, select fewer receivers or bake probes only.");
			result.coordinates[i].resize(mesh.faces.size() * 6);
			AppendCharts(mesh, i, charts, stop);
		}
		if (charts.empty())
			throw std::runtime_error("Select at least one opaque, non-skinned receiver.");
		for (const Chart& chart : charts)
			longest = (std::max)({longest, chart.length, chart.height});
		std::stable_sort(charts.begin(), charts.end(), [](const Chart& a, const Chart& b)
		{
			return a.height > b.height;
		});
		float low = 0, high = resolution / longest;
		for (int i = 0; i < 16; ++i)
		{
			if (stop.stop_requested())
				throw BackgroundJobCancelled();
			float middle = (low + high) * .5f;
			if (Pack(charts, resolution, middle))
				low = middle;
			else
				high = middle;
		}
		if (!Pack(charts, resolution, low))
			throw std::runtime_error("Raise atlas resolution for these receivers.");
		for (const Chart& chart : charts)
		{
			auto write = [&](int corner, float x, float y, bool pair = false)
			{
				int first = pair ? chart.otherFirst : chart.first;
				size_t i = (pair ? chart.pair : chart.face) * 6 + 2 * ((first + corner) % 3);
				std::vector<float>& coordinates = result.coordinates[chart.mesh];
				coordinates[i] = (chart.x + 1.5f + x * (chart.width - 3)) / resolution;
				coordinates[i + 1] = (chart.y + 1.5f + y * (chart.rows - 3)) / resolution;
			};
			write(0, 0, 0);
			if (chart.pair == SIZE_MAX)
			{
				write(1, 1, 0);
				write(2, chart.point, 1);
			}
			else
			{
				write(1, 1, 1);
				write(2, 1, 0);
				write(0, 1, 1, true);
				write(1, 0, 0, true);
				write(2, 0, 1, true);
			}
		}
		if (stop.stop_requested())
			throw BackgroundJobCancelled();
		result.atlas.resize(size_t(resolution) * resolution, float3::zero);
		return charts;
	}

	float2 Barycentric(const Chart& chart, int col, int row, size_t& face)
	{
		// Dilate the closest valid point into the one-texel bilinear gutter.
		float x = std::clamp(float(col - 1) / (chart.width - 3), 0.f, 1.f);
		float y = std::clamp(float(row - 1) / (chart.rows - 3), 0.f, 1.f);
		float u = std::clamp(x - chart.point * y, 0.f, 1 - y);
		int first = chart.first;
		face = chart.face;
		if (chart.pair != SIZE_MAX)
		{
			if (y > x)
			{
				first = chart.otherFirst;
				face = chart.pair;
				u = 1 - y;
				y = y - x;
			}
			else
			{
				u = y;
				y = x - y;
			}
		}
		float weights[3];
		weights[first] = 1 - u - y;
		weights[(first + 1) % 3] = u;
		weights[(first + 2) % 3] = y;
		return {weights[1], weights[2]};
	}

	struct Sample
	{
		float3 incoming;
		float3 bounce;
	};

	float RadicalInverse(int index, int base)
	{
		float weight = 1.f / base;
		float value = 0;
		while (index)
		{
			value += weight * (index % base);
			index /= base;
			weight /= base;
		}
		return value;
	}

	std::vector<Sample> Directions(int count, bool sphere)
	{
		std::vector<Sample> result;
		result.reserve(count);
		for (int i = 0; i < count; ++i)
		{
			float t = (i + .5f) / count;
			// Uniform sphere for RGB probes, cosine-weighted hemisphere for E / pi.
			float z = sphere ? 2 * t - 1 : sqrtf(t);
			float radius = sqrtf(1 - z * z);
			float angle = i * 2.39996323f;
			float secondary = RadicalInverse(i + 1, 2);
			float azimuth = 2 * pi * RadicalInverse(i + 1, 3);
			float r = sqrtf(1 - secondary);
			result.push_back({{cosf(angle) * radius, sinf(angle) * radius, z}, {cosf(azimuth) * r, sinf(azimuth) * r, sqrtf(secondary)}});
		}
		return result;
	}

	float3 Irradiance(const Tracer& tracer, const std::vector<Sample>& directions, float3 p, float3 n)
	{
		float3 tangent = (std::abs(n.y) < .95f ? float3::unitY : float3::unitX).Cross(n).Normalized();
		float3 bitangent = n.Cross(tangent);
		float3 light = float3::zero;
		for (const Sample& sample : directions)
		{
			float3 d = sample.incoming;
			float3 incoming = tangent * d.x + bitangent * d.y + n * d.z;
			light += tracer.Incident(p, incoming, sample.bounce);
		}
		return light / float(directions.size());
	}

	void PlaceProbes(const Bounds& box, float spacing, Result& result)
	{
		size_t count = 1;
		for (int i = 0; i < 3; ++i)
		{
			float extent = box.high[i] - box.low[i];
			float intervals = ceilf(extent / spacing) + 1;
			if (intervals > 255)
				throw std::runtime_error("Raise probe spacing. The grid exceeds 256 samples per axis.");
			result.dimensions[i] = int(intervals) + 1;
			result.origin[i] = box.low[i] - .5f * (intervals * spacing - extent);
			count *= result.dimensions[i];
		}
		if (count > 262144)
			throw std::runtime_error("Raise probe spacing. The grid exceeds 262144 samples.");
		result.probes.resize(count);
	}

	struct Row
	{
		const Chart* chart;
		int row;
	};
}

IndirectBake::Result IndirectBake::Run(const Scene& scene, const Options& options, std::stop_token stop, Progress& progress)
{
	if ((options.resolution && (options.resolution < 4 || options.resolution > 4096)) || options.samples < 1 || options.samples > 1024 ||
		!std::isfinite(options.spacing) || options.spacing < 0 || (!options.resolution && !options.spacing))
		throw std::runtime_error("Invalid indirect bake options.");
	Result result;
	if (stop.stop_requested())
		throw BackgroundJobCancelled();
	progress.completed = 0;
	progress.total = 0;
	Tracer tracer(scene, stop);
	std::vector<Chart> charts;
	if (options.resolution)
		charts = Layout(scene, options.resolution, result, stop);
	if (options.spacing)
		PlaceProbes(tracer.Box(), options.spacing, result);

	std::vector<Sample> hemisphere = Directions(options.samples, false);
	std::vector<Sample> sphere = Directions(options.samples * 2, true);
	std::vector<Row> rows;
	for (const Chart& chart : charts)
		for (int row = 0; row < chart.rows; ++row)
			rows.push_back({&chart, row});
	size_t total = rows.size() + result.probes.size();
	progress.total = total;
	BackgroundJobManager::ReportProgress(0, total);
	std::atomic_size_t next = 0;
	auto worker = [&](bool report)
	{
		while (!stop.stop_requested())
		{
			size_t i = next.fetch_add(1, std::memory_order_relaxed);
			if (i >= total)
				break;
			if (i < rows.size())
			{
				const Chart& chart = *rows[i].chart;
				int row = rows[i].row;
				for (int x = 0; x < chart.width; ++x)
				{
					if (stop.stop_requested())
						return;
					size_t index;
					float2 uv = Barycentric(chart, x, row, index);
					const IndirectBake::Face& face = scene.meshes[chart.mesh].faces[index];
					float3 n = Normal(face, uv);
					float3 p = Interpolate(face.point, uv) + n * bias;
					int pixel = (chart.y + row) * options.resolution + chart.x + x;
					result.atlas[pixel] = Irradiance(tracer, hemisphere, p, n);
				}
			}
			else
			{
				size_t j = i - rows.size();
				const int* size = result.dimensions;
				float3 cell(float(j % size[0]), float((j / size[0]) % size[1]), float(j / (size[0] * size[1])));
				float3 p = result.origin + cell * options.spacing;
				result.probes[j] = Irradiance(tracer, sphere, p, float3::unitY);
			}
			const uint64_t completed = progress.completed.fetch_add(1, std::memory_order_relaxed) + 1;
			if (report)
				BackgroundJobManager::ReportProgress(completed, total);
		}
	};

	std::vector<std::jthread> workers;
	unsigned int threads = std::clamp(std::thread::hardware_concurrency(), 2u, 13u) - 1;
	for (unsigned i = 1; i < threads && i < total; ++i)
		workers.emplace_back(worker, false);
	worker(true);
	workers.clear();
	if (stop.stop_requested())
		throw BackgroundJobCancelled();
	BackgroundJobManager::ReportProgress(total, total);
	return result;
}
