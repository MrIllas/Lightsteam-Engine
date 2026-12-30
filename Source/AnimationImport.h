#pragma once

#include "Animation.h"
#include "MeshRenderer.h"
#include "TextureSampling.h"
#include <functional>
#include <optional>
struct aiScene;
class ResourceModel;

namespace Animation
{
	struct Part
	{
		std::string name;
		Meshe mesh;
		std::string material;
		int sourceMaterial = -1;
	};

	struct SurfaceMap
	{
		int image = -1;
		int uv = 0;
		float4 transform = float4(1, 1, 0, 0);
		float rotation = 0;
		bool nearest = false;
		bool mipmaps = true;
		TextureSampling sampling{.anisotropic = true};
	};

	struct SurfaceLayers
	{
		float coat = 0, coatRoughness = 0, coatNormalScale = 1;
		float anisotropy = 0, anisotropyRotation = 0;
		float sheenRoughness = 0;
		float3 sheenColor = float3::zero;
		float transmission = 0, ior = 1.5f;
		float thickness = 0, attenuationDistance = 0;
		float3 attenuationColor = float3(1, 1, 1);
	};

	struct Surface
	{
		std::string name;
		bool pbr = false;
		bool doubleSided = false;
		bool blend = false;
		bool unlit = false;
		float cutoff = 0;
		float metallic = 1;
		float roughness = 1;
		float normalScale = 1;
		float occlusionStrength = 1;
		float4 color = float4(1, 1, 1, 1);
		float4 emission = float4(0, 0, 0, 1);
		std::map<std::string, SurfaceMap> maps;
		std::optional<SurfaceLayers> layers;
	};

	struct Model
	{
		Rig rig;
		std::vector<Part> parts;
		std::map<int, std::string> images;
		std::map<int, Surface> materials;
	};

	// Convert between the right-handed axes of model files and the left-handed axes of the engine.
	void MirrorX(Meshe& mesh);
	void MirrorX(Rig& rig);
	void GenerateTangents(Meshe& mesh, Skin* skin, bool flippedV, bool useUV1, bool logWarnings = true);
	Rig ImportRig(const aiScene& scene, const std::string& sourcePath = {});
	void ReimportClips(ResourceModel& model);
	// A custom reader can defer external images. Buffer requests have image index -1.
	using GltfReader = std::function<std::string(const std::string& uri, int image)>;
	Model ReadGltf(const std::string& path, const GltfReader& reader = {});
}
