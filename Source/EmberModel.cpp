#include "EmberMedia.h"
#include "GameConfig.h"
#include <assimp/cimport.h>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <algorithm>
#include <cmath>
#pragma comment(lib, "assimp.lib")

namespace Ember
{
	MeshPreview::MeshPreview(const fs::path& path)
	{
		std::string bytes = GameFiles::Read(path);
		std::string ext = Extension(Utf8(path));
		std::unique_ptr<const aiScene, decltype(&aiReleaseImport)> scene(
			aiImportFileFromMemory(bytes.data(), unsigned(bytes.size()),
				aiProcess_Triangulate | aiProcess_PreTransformVertices | aiProcess_ValidateDataStructure, ext.c_str() + 1),
			aiReleaseImport);
		if (!scene)
			throw std::runtime_error("Cannot preview this model.");
		for (unsigned i = 0; i < scene->mNumMaterials; ++i)
		{
			aiString texture;
			aiMaterial* material = scene->mMaterials[i];
			for (int type = aiTextureType_DIFFUSE; type <= aiTextureType_UNKNOWN; ++type)
			{
				if (material->GetTexture(aiTextureType(type), 0, &texture) != AI_SUCCESS)
					continue;
				if (texture.length && texture.C_Str()[0] != '*')
					textures.emplace_back(texture.C_Str());
			}
		}
		Point lo{FLT_MAX, FLT_MAX, FLT_MAX}, hi{-FLT_MAX, -FLT_MAX, -FLT_MAX};
		for (unsigned m = 0; m < scene->mNumMeshes; ++m)
		{
			aiMesh* mesh = scene->mMeshes[m];
			for (unsigned f = 0; f < mesh->mNumFaces; ++f)
			{
				aiFace& face = mesh->mFaces[f];
				if (face.mNumIndices != 3)
					continue;
				std::array<Ember::MeshPreview::Point, 3>& tri = triangles.emplace_back();
				if (triangles.size() > 1000000)
					throw std::runtime_error("Model exceeds the preview limit.");
				for (int j = 0; j < 3; ++j)
				{
					aiVector3t<float> p = mesh->mVertices[face.mIndices[j]];
					if (!std::isfinite(p.x + p.y + p.z))
						throw std::runtime_error("Invalid mesh vertex.");
					tri[j] = {p.x, p.y, p.z};
					lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
					hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
				}
			}
		}
		float span = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
		if (triangles.empty() || !std::isfinite(span) || span <= 0)
			throw std::runtime_error("No triangles to display.");
		for (std::array<Ember::MeshPreview::Point, 3>& tri : triangles)
		{
			for (Ember::MeshPreview::Point& p : tri)
			{
				p = {(p.x - lo.x - (hi.x - lo.x) / 2) / span, (p.y - lo.y - (hi.y - lo.y) / 2) / span, (p.z - lo.z - (hi.z - lo.z) / 2) / span};
			}
		}
	}

	// Depth-tested local preview. No project resources, materials or sidecars are created.
	Picture MeshPreview::Render(int size, float yaw, float pitch) const
	{
		Picture pic{size, size};
		pic.rgba.resize(size * size * 4, 0);
		std::vector<float> depth(size * size, -FLT_MAX);
		const float ca = cosf(yaw), sa = sinf(yaw), cb = cosf(pitch), sb = sinf(pitch);
		auto project = [&](Point p)
		{
			float x = p.x * ca - p.z * sa, z = p.x * sa + p.z * ca;
			return Point{size * (.5f + .63f * x), size * (.5f - .63f * (p.y * cb - z * sb)), size * .63f * (p.y * sb + z * cb)};
		};
		for (const std::array<Ember::MeshPreview::Point, 3>& tri : triangles)
		{
			Ember::MeshPreview::Point a = project(tri[0]), b = project(tri[1]), c = project(tri[2]);
			float u = b.x - a.x, v = b.y - a.y, w = b.z - a.z, i = c.x - a.x, j = c.y - a.y, k = c.z - a.z;
			float nx = v * k - w * j, ny = w * i - u * k, d = u * j - v * i;
			if (fabsf(d) < 1e-6f)
				continue;
			float light = .25f + .75f * fabsf((-.4f * nx - .65f * ny + .64f * d) / sqrtf(nx * nx + ny * ny + d * d));
			int left = std::max(0, int(std::min({a.x, b.x, c.x}))), right = std::min(size - 1, int(std::max({a.x, b.x, c.x})));
			int top = std::max(0, int(std::min({a.y, b.y, c.y}))), bottom = std::min(size - 1, int(std::max({a.y, b.y, c.y})));
			for (int y = top; y <= bottom; ++y)
			{
				for (int x = left; x <= right; ++x)
				{
					const float dx = x + .5f - a.x, dy = y + .5f - a.y;
					float s = (dx * j - dy * i) / d, t = (dy * u - dx * v) / d;
					if (s < 0 || t < 0 || s + t > 1)
						continue;
					int index = y * size + x;
					float z = a.z + s * w + t * k;
					if (depth[index] >= z)
						continue;
					depth[index] = z;
					unsigned char* px = pic.rgba.data() + 4 * index;
					px[0] = uint8_t(198 * light);
					px[1] = uint8_t(215 * light);
					px[2] = uint8_t(236 * light);
					px[3] = 255;
				}
			}
		}
		return pic;
	}
}

namespace Ember
{
	std::optional<uint64_t> ResponseUsage::Total() const
	{
		if (input && output)
			return *input + *output;
		return reportedTotal;
	}
}
