#include "BakedLighting.h"
#include "Tools/NlohmannUtilities.h"
#include "ComponentMeshRenderer.h"
#include "ComponentTransform.h"
#include "GameObject.h"
#include "GraphicsTexture.h"
#include "MeshRenderer.h"
#include "ModuleResources.h"
#include "Renderer.h"
#include "ResourceMesh.h"
#include "ResourceTexture.h"
#include "TextureImporter.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <map>
#include <numeric>
#include <stdexcept>

namespace
{
	using Json = nlohmann::ordered_json;

	// Texel capture caches survive edits, including undo and replacement of a scene.
	std::atomic<uint64_t> nextRevision{1};

	float Number(const Json& value)
	{
		if (!value.is_number() || !std::isfinite(value.get<float>()))
			throw std::runtime_error("Expected a finite lighting value.");
		return value.get<float>();
	}

	int Integer(const Json& value, int low, int high)
	{
		if (!value.is_number_integer() || value < low || value > high)
			throw std::runtime_error("Baked lighting index or size is out of range.");
		return value.get<int>();
	}

	float3 ReadVector(const Json& value)
	{
		if (!value.is_array() || value.size() != 3)
			throw std::runtime_error("Expected three lighting values.");
		return {Number(value[0]), Number(value[1]), Number(value[2])};
	}

	Json Vector(float3 value)
	{
		return {value.x, value.y, value.z};
	}

	std::string GeometrySignature(const MeshRenderer& mesh)
	{
		// Record only receiver geometry. Tangents and vertex colors can be edited independently.
		uint64_t hash = 14695981039346656037ull;
		auto add = [&](uint32_t value)
		{
			hash = (hash ^ value) * 1099511628211ull;
		};
		for (const Vertex& vertex : mesh.mesh.vertices)
		{
			for (float value : {vertex.position.x, vertex.position.y, vertex.position.z, vertex.normal.x, vertex.normal.y, vertex.normal.z,
					 vertex.texCoords.x, vertex.texCoords.y, vertex.uv1.x, vertex.uv1.y})
				add(std::bit_cast<uint32_t>(value));
		}
		for (unsigned int index : mesh.mesh.indices)
			add(index);
		return mesh.uuid + "/" + std::to_string(hash);
	}
}

LightProbeGrid::LightProbeGrid(const Json& data)
{
	bakeId = data.value("bake", "");
	origin = ReadVector(data.at("origin"));
	spacing = ReadVector(data.at("spacing"));
	if (spacing.MinElement() <= 0 || !std::isfinite(1.f / spacing.MinElement()))
		throw std::runtime_error("Probe spacing must be positive and representable.");
	const nlohmann::ordered_json& size = data.at("size");
	const nlohmann::ordered_json& values = data.at("samples");
	if (!size.is_array() || size.size() != 3)
		throw std::runtime_error("Set a 3D probe count.");
	size_t count = 1;
	for (int axis = 0; axis < 3; ++axis)
	{
		dimensions[axis] = Integer(size[axis], 2, 256);
		count *= dimensions[axis];
	}
	if (!values.is_array() || values.size() != count || count > 262144)
		throw std::runtime_error("Supply one RGB sample per grid point, up to 262144 samples.");
	samples.reserve(count);
	for (const nlohmann::ordered_json& value : values)
	{
		if (value.is_null())
		{
			samples.emplace_back(-1.f, -1.f, -1.f);
			continue;
		}
		float3 color = ReadVector(value);
		if (color.MinElement() < 0 || color.MaxElement() > 65504.f)
			throw std::runtime_error("Probe irradiance must be between 0 and 65504.");
		samples.push_back(color);
	}
	revision = nextRevision.fetch_add(1, std::memory_order_relaxed);
}

LightProbeGrid::~LightProbeGrid()
{
	if (atlas)
		Graphics::Destroy(atlas);
}

void LightProbeGrid::CheckInputs(const std::string& id)
{
	bool changed = !bakeId.empty() && id != bakeId;
	if (stale == changed)
		return;
	stale = changed;
	revision = nextRevision.fetch_add(1, std::memory_order_relaxed);
}

Json LightProbeGrid::Save() const
{
	nlohmann::ordered_json values = Json::array();
	for (float3 color : samples)
		values.push_back(color.x < 0 ? Json(nullptr) : Vector(color));
	Json result = {{"origin", Vector(origin)}, {"spacing", Vector(spacing)}, {"size", {dimensions[0], dimensions[1], dimensions[2]}},
		{"samples", std::move(values)}};
	if (!bakeId.empty())
		result["bake"] = bakeId;
	return result;
}

Graphics::LightmapBinding LightProbeGrid::Bind(Graphics::ObjectData& object) const
{
	if (stale)
		return {};
	// Tile the Z slices in a linear HDR image, using alpha for missing samples.
	if (!atlas)
	{
		const int columns = int(std::ceil(std::sqrt(float(dimensions[2]))));
		const int width = dimensions[0] * columns;
		const int height = dimensions[1] * ((dimensions[2] + columns - 1) / columns);
		size_t count;
		bool hdr = true;
		try
		{
			count = Graphics::ValidateRadiance(width, height);
		}
		catch (const std::runtime_error&)
		{
			// Keep trilinear filtering on devices without filterable HDR textures.
			hdr = false;
			count = size_t(width) * height * 4;
			for (float3 value : samples)
				gain = (std::max)(gain, value.MaxElement());
		}
		std::vector<float> pixels(count, 0.f);
		for (int z = 0; z < dimensions[2]; ++z)
		{
			for (int y = 0; y < dimensions[1]; ++y)
			{
				int row = (z / columns) * dimensions[1] + y;
				int col = (z % columns) * dimensions[0];
				for (int x = 0; x < dimensions[0]; ++x)
				{
					const float3& sample = samples[x + dimensions[0] * (y + dimensions[1] * z)];
					if (sample.x < 0)
						continue;
					float* pixel = &pixels[4 * (row * width + col + x)];
					std::copy_n(sample.ptr(), 3, pixel);
					pixel[3] = 1.f;
				}
			}
		}
		if (hdr)
			atlas = Graphics::CreateRadiance(width, height, pixels.data(), pixels.size());
		else
		{
			std::vector<uint8_t> bytes(count);
			for (size_t i = 0; i < count; ++i)
			{
				float scale = i % 4 == 3 ? 1.f : gain;
				bytes[i] = uint8_t(pixels[i] / scale * 255.f + .5f);
			}
			atlas = Graphics::CreateTexture(width, height, bytes.data(), false, false, true);
		}
	}
	// Each (dimension - 1) fits one byte. Their packed integer is exact in a float.
	int packed = 0;
	for (int axis = 0; axis < 3; ++axis)
	{
		object.lightmapST[axis] = origin[axis];
		object.indirect[axis] = 1.f / spacing[axis];
		packed |= (dimensions[axis] - 1) << (axis * 8);
	}
	object.lightmapST[3] = gain;
	object.indirect[3] = float(packed);
	return {atlas, 0};
}

bool LightProbeGrid::Sample(float3 world, float3& result) const
{
	if (stale)
		return false;
	int lower[3];
	float t[3];
	for (int axis = 0; axis < 3; ++axis)
	{
		float p = (world[axis] - origin[axis]) / spacing[axis];
		if (!std::isfinite(p) || p < 0 || p > dimensions[axis] - 1)
			return false;
		lower[axis] = (std::min)(int(p), dimensions[axis] - 2);
		t[axis] = p - lower[axis];
	}
	float3 sum = float3::zero;
	for (int mask = 0; mask < 8; ++mask)
	{
		int x = mask & 1;
		int y = (mask >> 1) & 1;
		int z = mask >> 2;
		float weight = (x ? t[0] : 1 - t[0]) * (y ? t[1] : 1 - t[1]) * (z ? t[2] : 1 - t[2]);
		if (weight <= 0)
			continue;
		int index = lower[0] + x + dimensions[0] * (lower[1] + y + dimensions[1] * (lower[2] + z));
		if (samples[index].x < 0)
			return false;
		sum += samples[index] * weight;
	}
	result = sum;
	return true;
}

BakedSurface::BakedSurface(const Json& data) : atlas(data.at("atlas").get<std::string>())
{
	if (atlas.Id().empty() || TextureLease::IsBuiltin(atlas.Id()))
		throw std::runtime_error("Choose a project lightmap texture.");
	if (data.contains("uv"))
		uv = Integer(data.at("uv"), 0, 2);
	if (data.contains("gain"))
		gain = Number(data.at("gain"));
	if (gain < 0 || gain > 65504.f)
		throw std::runtime_error("Lightmap gain must be between 0 and 65504.");
	if (data.contains("transform"))
	{
		const nlohmann::ordered_json& st = data.at("transform");
		if (!st.is_array() || st.size() != 4)
			throw std::runtime_error("Supply lightmap scale XY and offset XY.");
		for (int i = 0; i < 4; ++i)
			transform[i] = Number(st[i]);
		for (int i = 0; i < 2; ++i)
		{
			if (transform[i] <= 0 || transform[i + 2] < 0 || transform[i + 2] + transform[i] > 1)
				throw std::runtime_error("Lightmap scale and offset must stay inside the atlas.");
		}
	}
	if (uv == 2)
	{
		corners = data.value("corners", false);
		const nlohmann::ordered_json& values = data.at("coordinates");
		if (!values.is_array() || values.empty() || values.size() > 16777216 || values.size() % 2)
			throw std::runtime_error("Supply lightmap UVs as a flat array of pairs in mesh vertex order.");
		coordinates.reserve(values.size());
		for (const nlohmann::ordered_json& v : values)
			coordinates.push_back(Number(v));
	}
	signature = data.value("signature", "");
	bakeId = data.value("bake", "");
	if (data.contains("levels"))
	{
		const nlohmann::ordered_json& lods = data.at("levels");
		if (!lods.is_object() || lods.size() > 32)
			throw std::runtime_error("Invalid lightmap LODs.");
		for (const NlohmannUtilities::Item<const nlohmann::ordered_json>& idEntry : lods.items())
		{
			const std::string& id = idEntry.key();
			const nlohmann::ordered_json& level = idEntry.value();
			if (id.empty() || level.contains("levels") || level.at("atlas") != atlas.Id() || level.value("corners", false) != corners ||
				level.value("bake", "") != bakeId)
				throw std::runtime_error("Lightmap LODs must share the same atlas and vertex layout.");
			levels.emplace(id, std::make_unique<BakedSurface>(level));
		}
	}
	revision = nextRevision.fetch_add(1, std::memory_order_relaxed);
	if (!signature.empty())
	{
		const nlohmann::ordered_json& matrix = data.at("pose");
		if (!matrix.is_array() || matrix.size() != 16)
			throw std::runtime_error("Invalid bake transform.");
		for (int i = 0; i < 16; ++i)
			pose.ptr()[i] = Number(matrix[i]);
	}
}

BakedSurface::~BakedSurface()
{
	if (expanded)
		Graphics::Destroy(expanded);
	if (stream)
		Graphics::Destroy(stream);
}

Json BakedSurface::Save(bool includeCoordinates) const
{
	Json value = {{"atlas", atlas.Id()}, {"uv", uv}, {"transform", transform}, {"gain", gain}};
	if (corners)
		value["corners"] = true;
	if (!bakeId.empty())
		value["bake"] = bakeId;
	if (includeCoordinates)
	{
		for (const std::pair<const std::string, std::unique_ptr<BakedSurface>>& idEntry : levels)
		{
			const std::string& id = idEntry.first;
			const std::unique_ptr<BakedSurface>& level = idEntry.second;
			value["levels"][id] = level->Save();
		}
	}
	if (uv == 2 && includeCoordinates)
		value["coordinates"] = coordinates;
	if (!signature.empty())
	{
		value["signature"] = signature;
		value["pose"] = std::vector<float>(pose.ptr(), pose.ptr() + 16);
	}
	return value;
}

std::string BakedSurface::Signature(const MeshRenderer& mesh)
{
	return GeometrySignature(mesh);
}

void BakedSurface::CheckInputs(const std::string& id)
{
	bool changed = !bakeId.empty() && id != bakeId;
	if (stale == changed)
		return;
	stale = changed;
	revision = nextRevision.fetch_add(1, std::memory_order_relaxed);
	for (std::pair<const std::string, std::unique_ptr<BakedSurface>>& keyEntry : levels)
	{
		std::unique_ptr<BakedSurface>& level = keyEntry.second;
		level->CheckInputs(id);
	}
}

void BakedSurface::Stamp(const MeshRenderer& mesh, const float4x4& world)
{
	signature = Signature(mesh);
	pose = world;
	geometry = 0;
	revision = nextRevision.fetch_add(1, std::memory_order_relaxed);
}

namespace
{
	struct Face
	{
		float2 p[3];
		float minX, maxX, minY, maxY;
		size_t chart;
	};

	float Cross(float2 a, float2 b)
	{
		return a.x * b.y - a.y * b.x;
	}

	// All faces have counter-clockwise winding. Boundary contact is legal within a chart.
	bool Separated(const Face& a, const Face& b)
	{
		for (int edge = 0; edge < 3; ++edge)
		{
			float2 from = a.p[edge];
			float2 side = a.p[(edge + 1) % 3] - from;
			if (Cross(side, b.p[0] - from) <= 0 && Cross(side, b.p[1] - from) <= 0 && Cross(side, b.p[2] - from) <= 0)
				return true;
		}
		return false;
	}

	bool MissingPadding(const Face& a, const Face& b)
	{
		for (int edge = 0; edge < 3; ++edge)
		{
			float2 from = a.p[edge];
			float2 side = a.p[(edge + 1) % 3] - from;
			for (float2 point : b.p)
			{
				float2 delta = point - from;
				float t = std::clamp(delta.Dot(side) / side.LengthSq(), 0.f, 1.f);
				if ((delta - t * side).LengthSq() < 4.f)
					return true;
			}
		}
		return false;
	}
}

void BakedSurface::ValidateCharts(const Meshe& mesh, int uv, std::span<const float> coordinates, float width, float height)
{
	const size_t count = mesh.indices.empty() ? mesh.vertices.size() : mesh.indices.size();
	if (!count || count % 3 || width < 2 || height < 2)
		throw std::runtime_error("Lightmaps need triangles and at least a 2 by 2 texel region.");
	if (uv == 2 && coordinates.size() != mesh.vertices.size() * 2)
		throw std::runtime_error("Dedicated UV count must match the imported mesh vertex count.");
	std::vector<Face> faces(count / 3);
	std::vector<size_t> charts(faces.size());
	std::iota(charts.begin(), charts.end(), 0);
	auto root = [&](size_t i)
	{
		while (charts[i] != i)
		{
			charts[i] = charts[charts[i]];
			i = charts[i];
		}
		return i;
	};

	std::map<std::array<float, 4>, size_t> edges;
	for (size_t i = 0; i < faces.size(); ++i)
	{
		Face& face = faces[i];
		for (int c = 0; c < 3; ++c)
		{
			size_t j = mesh.indices.empty() ? 3 * i + c : mesh.indices[3 * i + c];
			const Vertex& vertex = mesh.vertices.at(j);
			float2 p = uv ? vertex.uv1 : vertex.texCoords;
			if (uv == 2)
				p = {coordinates[j * 2], coordinates[j * 2 + 1]};
			if (!p.IsFinite() || p.x < 0 || p.y < 0 || p.x > 1 || p.y > 1)
				throw std::runtime_error("Lightmap UVs must stay in the unit square.");
			face.p[c] = {p.x * width, p.y * height};
		}
		float2* p = face.p;
		float area = Cross(p[1] - p[0], p[2] - p[0]);
		if (std::abs(area) < 1e-8f)
			throw std::runtime_error("Missing or degenerate lightmap UVs.");
		if (area < 0)
			std::swap(p[1], p[2]);
		face.minX = (std::min)({p[0].x, p[1].x, p[2].x});
		face.maxX = (std::max)({p[0].x, p[1].x, p[2].x});
		face.minY = (std::min)({p[0].y, p[1].y, p[2].y});
		face.maxY = (std::max)({p[0].y, p[1].y, p[2].y});
		for (int c = 0; c < 3; ++c)
		{
			float2 a = p[c], b = p[(c + 1) % 3];
			if (a.x > b.x || (a.x == b.x && a.y > b.y))
				std::swap(a, b);
			std::pair<std::map<std::array<float, 4>, uint64_t>::iterator, bool> itPair = edges.emplace(std::array{a.x, a.y, b.x, b.y}, i);
			std::map<std::array<float, 4>, uint64_t>::iterator& it = itPair.first;
			bool& added = itPair.second;
			if (!added)
				charts[root(i)] = root(it->second);
		}
	}
	for (size_t i = 0; i < faces.size(); ++i)
		faces[i].chart = root(i);
	std::ranges::sort(faces, {}, &Face::minX);
	for (size_t i = 0; i < faces.size(); ++i)
	{
		const Face& a = faces[i];
		for (size_t j = i + 1; j < faces.size(); ++j)
		{
			const Face& b = faces[j];
			if (b.minX >= a.maxX + 2)
				break;
			if (b.minY >= a.maxY + 2 || a.minY >= b.maxY + 2)
				continue;
			if (!Separated(a, b) && !Separated(b, a))
				throw std::runtime_error("Lightmap triangles overlap. Choose separate bake UVs.");
			if (a.chart != b.chart && (MissingPadding(a, b) || MissingPadding(b, a)))
				throw std::runtime_error("Leave at least two atlas texels between lightmap charts.");
		}
	}
}

void BakedSurface::Validate(const MeshRenderer& mesh, Graphics::Handle handle, int width, int height)
{
	if (!handle)
		throw std::runtime_error("Lightmap texture unavailable.");
	if (!signature.empty() && Signature(mesh) != signature)
		throw std::runtime_error("Receiver geometry changed. Replace the stale bake.");
	if (corners && !mesh.mesh.indices.empty())
	{
		// Expand the baked draw only. The imported asset and all non-baked users keep
		// their original indices, UVs and vertex attributes.
		Meshe split;
		split.vertices.reserve(mesh.mesh.indices.size());
		for (unsigned int index : mesh.mesh.indices)
			split.vertices.push_back(mesh.mesh.vertices.at(index));
		ValidateCharts(split, uv, coordinates, width * transform[0], height * transform[1]);
		std::vector<Graphics::VertexData> vertices;
		vertices.reserve(split.vertices.size());
		for (const Vertex& vertex : split.vertices)
			vertices.push_back(vertex.Data());
		if (expanded)
			Graphics::Destroy(expanded);
		expanded = 0;
		expanded = Graphics::CreateMesh(vertices.data(), vertices.size(), nullptr, 0);
	}
	else
		ValidateCharts(mesh.mesh, uv, coordinates, width * transform[0], height * transform[1]);
	if (uv == 2 && !stream)
		stream = Graphics::CreateLightmapCoordinates(coordinates);
}

Graphics::LightmapBinding BakedSurface::Prepare(const MeshRenderer& mesh, const float4x4& world)
{
	if (stale)
	{
		problem = "Lighting inputs changed. Bake the scene again.";
		image = 0;
		return {};
	}
	ResourceTexture* texture = ResourceProperties::Instance()->Find<ResourceTexture>(atlas.Id().c_str());
	if (!texture || texture->environment || texture->normalMap || !texture->linear)
	{
		problem = "Choose a linear lightmap with Environment and Normal Map disabled.";
		image = 0;
		return {};
	}
	unsigned int handle = atlas.Binding().texture;
	bool changedPose = !signature.empty() && !pose.Equals(world, 1e-4f);
	if (changedPose || !handle)
	{
		problem = changedPose ? "Receiver moved. Replace the stale bake." : "Missing lightmap texture.";
		image = 0;
		return {};
	}
	if (geometry != mesh.Geometry() || image != handle)
	{
		geometry = mesh.Geometry();
		image = handle;
		try
		{
			const Texture& map = texture->texture->texture;
			Validate(mesh, handle, int(map.w), int(map.h));
			problem.clear();
		}
		catch (const std::exception& e)
		{
			problem = e.what();
		}
	}
	if (!problem.empty())
		return {};
	return {image, stream};
}

void BakedSurface::Apply(Graphics::ObjectData& object) const
{
	std::ranges::copy(transform, object.lightmapST);
	std::fill_n(object.indirect, 3, gain);
	object.indirect[3] = -float(uv + 1);
}

Graphics::LightmapBinding BakedSurface::Bind(
	const LightProbeGrid* probes, const RenderItem& item, Graphics::ObjectData& object, Graphics::Handle* geometry)
{
	ComponentMeshRenderer* renderer = item.component;
	if (!renderer)
		return {};
	BakedSurface* surface = renderer->lightmap.get();
	if (surface && item.lod)
	{
		std::map<std::string, std::unique_ptr<BakedSurface>>::iterator found = surface->levels.find(item.lod->uuid);
		surface = found != surface->levels.end() ? found->second.get() : nullptr;
	}
	if (surface && renderer->skinIndex < 0 && renderer->Resource() && (!surface->corners || geometry))
	{
		MeshRenderer* mesh = item.lod ? item.lod : renderer->Resource()->meshRenderer;
		if (mesh)
		{
			// Pixel snapping changes the visual pose only.
			ComponentTransform* transform = renderer->owner ? renderer->owner->GetComponent<ComponentTransform>(TRANSFORM) : nullptr;
			Graphics::LightmapBinding binding = surface->Prepare(*mesh, transform ? transform->GetWorldMatrix() : item.pose);
			if (binding.atlas)
			{
				if (geometry && surface->expanded)
					*geometry = surface->expanded;
				surface->Apply(object);
				return binding;
			}
		}
	}
	if (probes)
		return probes->Bind(object);
	return {};
}

bool LightProbeGrid::Stale() const
{
	return stale;
}

const std::string& LightProbeGrid::BakeId() const
{
	return bakeId;
}

size_t LightProbeGrid::Count() const
{
	return samples.size();
}

uint64_t LightProbeGrid::Revision() const
{
	return revision;
}

bool BakedSurface::SplitVertices() const
{
	return corners;
}

bool BakedSurface::Stale() const
{
	return stale;
}

const std::string& BakedSurface::BakeId() const
{
	return bakeId;
}

const std::string& BakedSurface::Problem() const
{
	return problem;
}

uint64_t BakedSurface::Revision() const
{
	return revision;
}
