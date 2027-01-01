#pragma once

#include "Graphics.h"
#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float3.h"
#include "MathGeoLib/include/Math/float4.h"

#include <atomic>
#include <stop_token>
#include <vector>

// Editor-only CPU snapshot. No worker holds pointers to live scene or GPU objects.
namespace IndirectBake
{
	struct Texture
	{
		int width = 0, height = 0;
		std::vector<float4> pixels;
		TextureSampling sampling{};
		bool nearest = false;
		float4 Sample(float2 uv, bool panorama = false) const;
	};

	struct Surface
	{
		float3 diffuse = float3::one;
		float3 emission = float3::zero;
		float metallic = 0;
		int albedoMap = -1;
		int emissionMap = -1;
		int metallicMap = -1;
		float cutoff = 0;
		bool casts = true;
	};

	struct Face
	{
		float3 point[3];
		float3 normal[3];
		float2 uv[3];
		float2 emissionUV[3];
		float2 metallicUV[3];
		float4 color[3] = {float4(1, 1, 1, 1), float4(1, 1, 1, 1), float4(1, 1, 1, 1)};
	};

	struct Mesh
	{
		size_t surface = 0;
		bool visible = true;
		bool receiver = true;
		std::vector<Face> faces;
	};

	struct Scene
	{
		std::vector<Mesh> meshes;
		std::vector<Surface> surfaces;
		std::vector<Texture> textures;
		std::vector<Graphics::LightData> lights;
		float3 sky = float3::zero;
		int panorama = -1;
		float rotation = 0;
	};

	struct Options
	{
		int resolution = 512; // Zero disables lightmaps.
		int samples = 32;
		float spacing = 2.f; // Zero disables probes.
	};

	struct Result
	{
		std::vector<std::vector<float>> coordinates;
		std::vector<float3> atlas;
		float3 origin = float3::zero;
		int dimensions[3]{};
		std::vector<float3> probes;
	};

	struct Progress
	{
		std::atomic_size_t completed = 0;
		std::atomic_size_t total = 0;
	};

	Result Run(const Scene& scene, const Options& options, std::stop_token stop, Progress& progress);
}
